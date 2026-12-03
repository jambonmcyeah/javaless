#include "backend/android17/os/bootstrap/dex/dex_catalog.hpp"
#include "backend/android17/os/bootstrap/parcel/parcel_compiler.hpp"
#include "backend/android17/os/bootstrap/parcel/parcel_native_compiler.hpp"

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
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr std::uintmax_t max_dex_bytes = 64U * 1024U * 1024U;
constexpr std::size_t max_dex_images = 32;

struct ReaderReport {
    backend::android17::os::detail::SnapshotMethod root;
    std::size_t instructions = 0;
    std::uint32_t registers = 0;
    std::size_t native_bytes = 0;
    bool emitted = false;
    bool rx_mapped = false;
    std::vector<std::string> source_methods;
    std::vector<std::string> resolved_constants;
    std::string failure_stage;
    std::string error;
};

struct SyntheticProfile {
    std::string name = "default-zero";
    std::map<std::string, std::int64_t> static_fields;
    std::map<std::string, std::string> reference_types;
    std::map<std::string, std::optional<std::string>> class_loaders;
};

[[nodiscard]] llvm::json::Object profile_json(const SyntheticProfile& profile) {
    llvm::json::Object fields;
    for (const auto& [key, value] : profile.static_fields) fields[key] = value;
    llvm::json::Object types;
    for (const auto& [key, value] : profile.reference_types) types[key] = value;
    llvm::json::Object loaders;
    for (const auto& [key, value] : profile.class_loaders)
        loaders[key] = value ? llvm::json::Value(*value) : llvm::json::Value(nullptr);
    return llvm::json::Object{{"schema_version", 1}, {"name", profile.name}, {"static_fields", std::move(fields)},
            {"reference_types", std::move(types)}, {"class_loaders", std::move(loaders)}};
}

[[nodiscard]] std::expected<SyntheticProfile, std::string> read_profile(const std::filesystem::path& path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > 64 * 1024) return std::unexpected("cannot read bounded synthetic profile");
    std::ifstream input(path, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!input.read(bytes.data(), static_cast<std::streamsize>(bytes.size())))
        return std::unexpected("cannot read complete synthetic profile");
    auto parsed = llvm::json::parse(bytes);
    if (!parsed) return std::unexpected(llvm::toString(parsed.takeError()));
    const auto* object = parsed->getAsObject();
    if (!object || object->getInteger("schema_version") != 1)
        return std::unexpected("unsupported synthetic profile schema");
    SyntheticProfile result;
    const auto name = object->getString("name");
    if (!name || name->empty() || name->size() > 128)
        return std::unexpected("synthetic profile requires a bounded name");
    result.name = name->str();
    const auto* fields = object->getObject("static_fields");
    const auto* types = object->getObject("reference_types");
    const auto* loaders = object->getObject("class_loaders");
    if (!fields || !types || !loaders || fields->size() > 256 || types->size() > 256 || loaders->size() > 256)
        return std::unexpected("synthetic profile requires bounded field/type/loader maps");
    for (const auto& [key, value] : *fields) {
        const auto number = value.getAsInteger();
        if (!number) return std::unexpected("synthetic static field must have an integer value");
        result.static_fields.emplace(key.str(), *number);
    }
    for (const auto& [key, value] : *types) {
        const auto type = value.getAsString();
        if (!type || type->empty()) return std::unexpected("synthetic receiver type must be a descriptor");
        result.reference_types.emplace(key.str(), type->str());
    }
    for (const auto& [key, value] : *loaders) {
        if (value.kind() == llvm::json::Value::Null) {
            result.class_loaders.emplace(key.str(), std::nullopt);
        } else if (const auto type = value.getAsString()) {
            result.class_loaders.emplace(key.str(), type->str());
        } else return std::unexpected("synthetic class loader must be null or a descriptor");
    }
    return result;
}

template<class Range>
[[nodiscard]] llvm::json::Array string_array(const Range& values) {
    llvm::json::Array result;
    for (const auto& value : values) result.push_back(value);
    return result;
}

[[nodiscard]] std::expected<backend::android17::os::detail::DexImage, std::string>
read_dex(const std::filesystem::path& path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > max_dex_bytes) {
        return std::unexpected("cannot read bounded DEX input: " + path.string());
    }
    std::ifstream input(path, std::ios::binary);
    backend::android17::os::detail::DexImage image{path.string(), path.filename().string(), {}};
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
    backend::android17::os::detail::DexCatalog& catalog;
    SyntheticProfile profile;
    std::map<std::string, backend::android17::os::detail::SnapshotObjectId> object_ids;
    std::map<backend::android17::os::detail::SnapshotObjectId, std::string> descriptors{
        {1, "Landroid/content/pm/ApplicationInfo;"},
        {2, "Landroid/content/res/Configuration;"},
    };
    std::map<backend::android17::os::detail::SnapshotObjectId, std::string> class_descriptors;
    std::set<std::string> used_static_fields;
    std::set<std::string> used_reference_types;
    std::set<std::string> used_class_loaders;

    explicit SyntheticResolver(backend::android17::os::detail::DexCatalog& source, SyntheticProfile assumptions)
        : catalog(source), profile(std::move(assumptions)) {}

    [[nodiscard]] backend::android17::os::detail::SnapshotValue object(std::string key, const std::string& type) {
        const auto [found, inserted] = object_ids.try_emplace(
            std::move(key), static_cast<backend::android17::os::detail::SnapshotObjectId>(100 + object_ids.size()));
        (void)inserted;
        descriptors[found->second] = type;
        return {backend::android17::os::detail::SnapshotValue::Kind::Object, 0, found->second, type};
    }

    [[nodiscard]] backend::android17::os::detail::SnapshotValue class_object(const std::string& descriptor) {
        auto value = object("class:" + descriptor, "Ljava/lang/Class;");
        class_descriptors[value.object] = descriptor;
        return value;
    }

    [[nodiscard]] llvm::json::Object used_overrides() const {
        return llvm::json::Object{{"static_fields", string_array(used_static_fields)},
                {"reference_types", string_array(used_reference_types)},
                {"class_loaders", string_array(used_class_loaders)}};
    }

    [[nodiscard]] backend::android17::os::detail::ParcelCompileResolver resolver() {
        backend::android17::os::detail::ParcelCompileResolver result;
        result.read_field = [this](const backend::android17::os::detail::SnapshotField& field,
                                   backend::android17::os::detail::SnapshotObjectId receiver,
                                   backend::android17::os::detail::SnapshotValue* value, std::string* error) {
            *value = {};
            if (field.descriptor.empty()) {
                *error = "empty fixture field type";
                return false;
            }
            const std::string field_key = field.owner + "->" + field.name + ":" + field.descriptor;
            if (field.descriptor.front() != 'L' && field.descriptor.front() != '[') {
                if (!field.is_static) {
                    *error = "extractor tried to freeze an instance primitive: " +
                             field.owner + "->" + field.name;
                    return false;
                }
                value->kind = field.descriptor == "J" ? backend::android17::os::detail::SnapshotValue::Kind::Int64
                                                      : backend::android17::os::detail::SnapshotValue::Kind::Int32;
                value->bits = 0;
                if (const auto found = profile.static_fields.find(field_key); found != profile.static_fields.end()) {
                    value->bits = static_cast<std::uint64_t>(found->second);
                    used_static_fields.insert(field_key);
                }
                return true;
            }
            std::string type = field.descriptor;
            if (const auto found = profile.reference_types.find(field_key); found != profile.reference_types.end()) {
                type = found->second;
                used_reference_types.insert(field_key);
            }
            *value = object(std::to_string(receiver) + ":" + field_key, type);
            return true;
        };
        result.read_static = [](const backend::android17::os::detail::SnapshotMethod& method,
                                backend::android17::os::detail::SnapshotValue*, std::string* error) {
            *error = "fixture cannot execute framework method " + method.owner + "->" + method.name;
            return false;
        };
        result.resolve_virtual = [this](backend::android17::os::detail::SnapshotObjectId receiver,
                                        const backend::android17::os::detail::SnapshotMethod& method,
                                        backend::android17::os::detail::SnapshotMethod* resolved, std::string* error) {
            const auto found = descriptors.find(receiver);
            if (found == descriptors.end()) {
                *error = "fixture cannot prove concrete dispatch for " + method.owner + "->" + method.name;
                return false;
            }
            *resolved = method;
            resolved->owner = found->second;
            if (resolved->owner != method.owner) {
                const auto implementation = catalog.find_method(*resolved);
                if (!implementation) {
                    *error = implementation.error();
                    return false;
                }
            }
            return true;
        };
        result.resolve_class = [this](const backend::android17::os::detail::SnapshotMethod&, const std::string& descriptor,
                                      backend::android17::os::detail::SnapshotMetadata* metadata, std::string*) {
            metadata->value = class_object(descriptor);
            metadata->dependency = "synthetic class descriptor=" + descriptor;
            return true;
        };
        result.read_class_metadata = [this](backend::android17::os::detail::SnapshotObjectId receiver,
                                            const backend::android17::os::detail::SnapshotMethod& method,
                                            backend::android17::os::detail::SnapshotMetadata* metadata, std::string* error) {
            if (method.owner == "Ljava/lang/Object;" && method.name == "getClass" &&
                method.descriptor == "()Ljava/lang/Class;") {
                const auto found = descriptors.find(receiver);
                if (found == descriptors.end()) {
                    *error = "fixture has no concrete object descriptor";
                    return false;
                }
                metadata->value = class_object(found->second);
                metadata->dependency = "synthetic object class=" + found->second;
                return true;
            }
            const auto found = class_descriptors.find(receiver);
            if (method.owner != "Ljava/lang/Class;" || found == class_descriptors.end()) {
                *error = "fixture has no represented Class descriptor";
                return false;
            }
            const auto& descriptor = found->second;
            if (method.descriptor == "()Z" && (method.name == "isPrimitive" || method.name == "isArray")) {
                const bool value = method.name == "isPrimitive"
                    ? descriptor.size() == 1 && std::string_view("VZBSCIJFD").find(descriptor[0]) != std::string_view::npos
                    : descriptor.starts_with('[');
                metadata->value = {backend::android17::os::detail::SnapshotValue::Kind::Int32, value ? 1U : 0U, 0, {}};
            } else if (method.name == "getClassLoader" && method.descriptor == "()Ljava/lang/ClassLoader;") {
                const auto loader = profile.class_loaders.find(descriptor);
                if (loader == profile.class_loaders.end()) {
                    *error = "fixture requires an explicit synthetic class loader for " + descriptor;
                    return false;
                }
                used_class_loaders.insert(descriptor);
                metadata->value = loader->second
                    ? object("loader:" + descriptor, *loader->second)
                    : backend::android17::os::detail::SnapshotValue{backend::android17::os::detail::SnapshotValue::Kind::Object, 0, 0, "Ljava/lang/ClassLoader;"};
            } else {
                *error = "fixture does not model Class metadata method " + method.name;
                return false;
            }
            metadata->dependency = "synthetic Class " + descriptor + "->" + method.name;
            return true;
        };
        return result;
    }
};

[[nodiscard]] ReaderReport inspect_reader(backend::android17::os::detail::DexCatalog& catalog,
                                          const backend::android17::os::detail::ParcelCompileResolver& resolver,
                                          const backend::android17::os::detail::SnapshotMethod& root,
                                          backend::android17::os::detail::SnapshotObjectId receiver) {
    ReaderReport report{};
    report.root = root;
    backend::android17::os::detail::CompiledParcelReader reader;
    if (!backend::android17::os::detail::CompileParcelReader(catalog, resolver, root, receiver, &reader, &report.error)) {
        report.failure_stage = "reader_analysis";
        return report;
    }
    report.instructions = reader.program.instructions.size();
    report.registers = reader.program.register_count;
    report.source_methods = reader.source_methods;
    report.resolved_constants = reader.resolved_constants;
    backend::android17::os::detail::NativeParcelProgram native;
    if (!backend::android17::os::detail::CompileNativeParcel(reader.program, &native, &report.error)) {
        report.failure_stage = "native_codegen";
        return report;
    }
    report.emitted = true;
    report.native_bytes = native.code.size();
    backend::android17::os::detail::MappedNativeParcelProgram mapped;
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
                  bool json, bool passed, const SyntheticResolver& assumptions) {
    const bool arm = backend::android17::os::detail::CurrentNativeParcelArchitecture() ==
                     backend::android17::os::detail::NativeParcelArchitecture::AArch64;
    if (!json) {
        std::cout << "Host source/codegen inspection only; synthetic profile=" << assumptions.profile.name << '\n'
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
            {"source_methods", string_array(reader.source_methods)},
            {"resolved_constants", string_array(reader.resolved_constants)},
            {"rx_mapped", reader.rx_mapped}, {"executed", false},
            {"status", reader.rx_mapped ? "passed" : "failed"},
            {"failure_stage", reader.failure_stage}, {"error", llvm::json::fixUTF8(reader.error)},
        });
    }
    llvm::json::Object report{
        {"schema_version", 1}, {"status", passed ? "passed" : "failed"},
        {"llvm_header_version", LLVM_VERSION_STRING},
        {"native_target", arm ? "aarch64-unknown-linux-android" : "x86_64-unknown-linux-android"},
        {"host_only", true}, {"synthetic_static_gate_default", false},
        {"synthetic_static_primitive_default", 0}, {"framework_method_execution", false},
        {"synthetic_profile", profile_json(assumptions.profile)},
        {"synthetic_overrides_used", assumptions.used_overrides()},
        {"real_parcel_execution", false}, {"device_writer_oracle", false},
        {"android_arm64_device_validation", false},
        {"catalog_error", llvm::json::fixUTF8(catalog_error)}, {"readers", std::move(entries)},
    };
    llvm::outs() << llvm::json::Value(std::move(report)) << '\n';
}

}  // namespace

int main(int argc, char** argv) {
    bool json = false;
    std::optional<std::filesystem::path> profile_path;
    std::vector<std::filesystem::path> images;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--json") json = true;
        else if (argument == "--profile" && index + 1 < argc && !profile_path) profile_path = argv[++index];
        else if (argument.starts_with("--")) {
            std::cerr << "unknown or incomplete probe option: " << argument << '\n';
            return 2;
        } else images.emplace_back(argv[index]);
    }
    if (images.empty() || images.size() > max_dex_images) {
        std::cerr << "usage: parcel_compiler_framework_smoke [--json] [--profile JSON] classes.dex [...]\n";
        return 2;
    }
    SyntheticProfile profile;
    if (profile_path) {
        auto parsed = read_profile(*profile_path);
        if (!parsed) {
            std::cerr << parsed.error() << '\n';
            return 2;
        }
        profile = std::move(*parsed);
    }
    backend::android17::os::detail::DexCatalog catalog;
    SyntheticResolver assumptions(catalog, std::move(profile));
    for (const auto& path : images) {
        auto image = read_dex(path);
        if (!image) {
            write_report({}, image.error(), json, false, assumptions);
            return 1;
        }
        auto added = catalog.add_image(*image);
        if (!added) {
            write_report({}, added.error(), json, false, assumptions);
            return 1;
        }
    }
    const auto resolver = assumptions.resolver();
    const std::array roots{
        backend::android17::os::detail::SnapshotMethod{"Landroid/content/pm/ApplicationInfo;", "<init>", "(Landroid/os/Parcel;)V"},
        backend::android17::os::detail::SnapshotMethod{"Landroid/content/res/Configuration;", "readFromParcel", "(Landroid/os/Parcel;)V"},
    };
    std::vector<ReaderReport> reports;
    bool passed = true;
    for (std::size_t index = 0; index < roots.size(); ++index) {
        reports.push_back(inspect_reader(catalog, resolver, roots[index],
                                        static_cast<backend::android17::os::detail::SnapshotObjectId>(index + 1)));
        passed = passed && reports.back().rx_mapped;
    }
    write_report(reports, {}, json, passed, assumptions);
    return passed ? 0 : 1;
}
