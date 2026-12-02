#include "bootstrap/lief_catalog.h"
#include "bootstrap/parcel_compiler.h"
#include "bootstrap/parcel_native_compiler.h"

#include <llvm/Config/llvm-config.h>
#include <llvm/Support/JSON.h>
#include <llvm/Support/raw_ostream.h>

#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr std::uintmax_t max_dex_bytes = 64U * 1024U * 1024U;
constexpr std::size_t max_dex_images = 32;

struct ReaderReport {
    execapp::SnapshotMethod root;
    std::size_t instructions = 0;
    std::uint32_t registers = 0;
    std::size_t native_bytes = 0;
    bool emitted = false;
    bool rx_mapped = false;
    std::string failure_stage;
    std::string error;
};

[[nodiscard]] std::expected<execapp::DexImage, std::string>
read_dex(const std::filesystem::path& path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > max_dex_bytes) {
        return std::unexpected("cannot read bounded DEX input: " + path.string());
    }
    std::ifstream input(path, std::ios::binary);
    execapp::DexImage image{path.string(), path.filename().string(), {}};
    image.bytes.resize(static_cast<std::size_t>(size));
    if (!input.read(reinterpret_cast<char*>(image.bytes.data()),
                    static_cast<std::streamsize>(image.bytes.size()))) {
        return std::unexpected("cannot read complete DEX input: " + path.string());
    }
    return image;
}

// These are synthetic source-inspection assumptions, not device observations.
// The actual Android bootstrap snapshots real fields and writer probes instead.
struct SyntheticResolver {
    std::map<std::string, execapp::SnapshotObjectId> object_ids;
    std::map<execapp::SnapshotObjectId, std::string> descriptors{
        {1, "Landroid/content/pm/ApplicationInfo;"},
        {2, "Landroid/content/res/Configuration;"},
    };

    [[nodiscard]] execapp::ParcelCompileResolver resolver() {
        execapp::ParcelCompileResolver result;
        result.read_field = [this](const execapp::SnapshotField& field,
                                   execapp::SnapshotObjectId receiver,
                                   execapp::SnapshotValue* value, std::string* error) {
            *value = {};
            if (field.descriptor.empty()) {
                *error = "empty fixture field type";
                return false;
            }
            if (field.descriptor.front() != 'L' && field.descriptor.front() != '[') {
                if (!field.is_static) {
                    *error = "extractor tried to freeze an instance primitive: " +
                             field.owner + "->" + field.name;
                    return false;
                }
                value->kind = field.descriptor == "J" ? execapp::SnapshotValue::Kind::Int64
                                                      : execapp::SnapshotValue::Kind::Int32;
                value->bits = 0;
                return true;
            }
            value->kind = execapp::SnapshotValue::Kind::Object;
            value->runtime_descriptor = field.descriptor;
            const auto key = std::to_string(receiver) + field.owner + "->" + field.name;
            const auto [found, inserted] = object_ids.try_emplace(
                key, static_cast<execapp::SnapshotObjectId>(100 + object_ids.size()));
            (void)inserted;
            value->object = found->second;
            descriptors[value->object] = value->runtime_descriptor;
            return true;
        };
        result.read_static = [](const execapp::SnapshotMethod& method,
                                execapp::SnapshotValue*, std::string* error) {
            *error = "fixture cannot execute framework method " + method.owner + "->" + method.name;
            return false;
        };
        result.resolve_virtual = [this](execapp::SnapshotObjectId receiver,
                                        const execapp::SnapshotMethod& method,
                                        execapp::SnapshotMethod* resolved, std::string* error) {
            const auto found = descriptors.find(receiver);
            if (found == descriptors.end() || found->second != method.owner) {
                *error = "fixture cannot prove concrete dispatch for " + method.owner + "->" + method.name;
                return false;
            }
            *resolved = method;
            return true;
        };
        return result;
    }
};

[[nodiscard]] ReaderReport inspect_reader(execapp::LiefCatalog& catalog,
                                          const execapp::ParcelCompileResolver& resolver,
                                          const execapp::SnapshotMethod& root,
                                          execapp::SnapshotObjectId receiver) {
    ReaderReport report{};
    report.root = root;
    execapp::CompiledParcelReader reader;
    if (!execapp::CompileParcelReader(catalog, resolver, root, receiver, &reader, &report.error)) {
        report.failure_stage = "reader_analysis";
        return report;
    }
    report.instructions = reader.program.instructions.size();
    report.registers = reader.program.register_count;
    execapp::NativeParcelProgram native;
    if (!execapp::CompileNativeParcel(reader.program, &native, &report.error)) {
        report.failure_stage = "native_codegen";
        return report;
    }
    report.emitted = true;
    report.native_bytes = native.code.size();
    execapp::MappedNativeParcelProgram mapped;
    if (!mapped.Load(std::move(native), &report.error)) {
        report.failure_stage = "rx_mapping";
        return report;
    }
    report.rx_mapped = true;
    // Do not invoke mapped.entry(): no validated Android writer samples are
    // supplied by these JAR inputs, so real-Parcel execution remains unproven.
    return report;
}

void write_report(const std::vector<ReaderReport>& readers, const std::string& catalog_error,
                  bool json, bool passed) {
    const bool arm = execapp::CurrentNativeParcelArchitecture() ==
                     execapp::NativeParcelArchitecture::AArch64;
    if (!json) {
        std::cout << "Host source/codegen inspection only; synthetic static gates are false.\n"
                  << "Real Parcel execution and Android writer/device validation: NOT RUN.\n";
        if (!catalog_error.empty()) std::cerr << catalog_error << '\n';
        for (const auto& reader : readers) {
            std::cout << reader.root.owner << " instructions=" << reader.instructions
                      << " registers=" << reader.registers << " native_bytes=" << reader.native_bytes
                      << " mapped=" << (reader.rx_mapped ? "rx" : "not_mapped") << '\n';
            if (!reader.error.empty()) std::cerr << reader.failure_stage << ": " << reader.error << '\n';
        }
        return;
    }
    llvm::json::Array entries;
    for (const auto& reader : readers) {
        entries.push_back(llvm::json::Object{
            {"owner", reader.root.owner}, {"method", reader.root.name},
            {"descriptor", reader.root.descriptor},
            {"instructions", reader.instructions}, {"registers", reader.registers},
            {"native_bytes", reader.native_bytes}, {"native_emitted", reader.emitted},
            {"rx_mapped", reader.rx_mapped}, {"executed", false},
            {"status", reader.rx_mapped ? "passed" : "failed"},
            {"failure_stage", reader.failure_stage}, {"error", llvm::json::fixUTF8(reader.error)},
        });
    }
    llvm::json::Object report{
        {"schema_version", 1}, {"status", passed ? "passed" : "failed"},
        {"llvm_header_version", LLVM_VERSION_STRING},
        {"native_target", arm ? "aarch64-unknown-linux-android" : "x86_64-unknown-linux-android"},
        {"host_only", true}, {"synthetic_static_gate_value", false},
        {"synthetic_static_primitive_value", 0}, {"framework_method_execution", false},
        {"real_parcel_execution", false}, {"device_writer_oracle", false},
        {"android_arm64_device_validation", false},
        {"catalog_error", llvm::json::fixUTF8(catalog_error)}, {"readers", std::move(entries)},
    };
    llvm::outs() << llvm::json::Value(std::move(report)) << '\n';
}

}  // namespace

int main(int argc, char** argv) {
    const bool json = argc > 1 && std::string_view(argv[1]) == "--json";
    const int first = json ? 2 : 1;
    if (argc <= first || static_cast<std::size_t>(argc - first) > max_dex_images) {
        std::cerr << "usage: parcel_compiler_framework_smoke [--json] classes.dex [classes2.dex ...]\n";
        return 2;
    }
    execapp::LiefCatalog catalog;
    std::string error;
    for (int index = first; index < argc; ++index) {
        auto image = read_dex(argv[index]);
        if (!image || !catalog.AddImage(*image, &error)) {
            write_report({}, image ? error : image.error(), json, false);
            return 1;
        }
    }
    SyntheticResolver assumptions;
    const auto resolver = assumptions.resolver();
    const std::array roots{
        execapp::SnapshotMethod{"Landroid/content/pm/ApplicationInfo;", "<init>", "(Landroid/os/Parcel;)V"},
        execapp::SnapshotMethod{"Landroid/content/res/Configuration;", "readFromParcel", "(Landroid/os/Parcel;)V"},
    };
    std::vector<ReaderReport> reports;
    bool passed = true;
    for (std::size_t index = 0; index < roots.size(); ++index) {
        reports.push_back(inspect_reader(catalog, resolver, roots[index],
                                        static_cast<execapp::SnapshotObjectId>(index + 1)));
        passed = passed && reports.back().rx_mapped;
    }
    write_report(reports, {}, json, passed);
    return passed ? 0 : 1;
}
