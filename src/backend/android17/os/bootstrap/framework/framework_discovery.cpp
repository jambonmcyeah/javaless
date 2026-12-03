#include "backend/android17/os/bootstrap/framework/framework_discovery.hpp"

#include "backend/android17/os/bootstrap/framework/framework_snapshot.hpp"
#include "backend/common/os/bootstrap/dex/dex_catalog.hpp"
#include "backend/android17/os/bootstrap/parcel/parcel_compiler.hpp"
#include "backend/android17/os/bootstrap/parcel/parcel_native_compiler.hpp"
#include "backend/android17/os/parcel/readers/parcel_memory_reader.hpp"
#include "backend/android17/os/parcel/readers/native_parcel_reader.hpp"

#include <android/binder_parcel.h>

#include <algorithm>
#include <array>
#include <exception>
#include <expected>
#include <iomanip>
#include <map>
#include <memory>
#include <sstream>
#include <string_view>
#include <utility>

namespace backend::android17::os::detail {
namespace {

constexpr size_t kMaxTraceEntries = 256;
constexpr size_t kMaxTraceBytes = 4096;
constexpr size_t kMaxClassRequests = 64;
constexpr size_t kMaxTraceLogEntries = 16;

bool Fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

using Diagnostics = DiscoveryDiagnostics;

bool NormalizeTrace(const std::vector<std::string>& source, std::vector<std::string>* result,
                    const char* description, std::string* error) {
    if (source.size() > kMaxTraceEntries)
        return Fail(error, std::string(description) + " exceeds the dependency trace bound");
    for (const auto& entry : source) {
        if (entry.empty() || entry.size() > kMaxTraceBytes || entry.find('\0') != std::string::npos)
            return Fail(error, std::string(description) + " contains an invalid dependency trace");
    }
    *result = source;
    std::sort(result->begin(), result->end());
    result->erase(std::unique(result->begin(), result->end()), result->end());
    return true;
}

// This is a compact diagnostic identity, not an authenticity check. Approval
// compares the complete encoded program and complete dependency traces below;
// it never relies on fingerprint equality.
std::string SchemaFingerprint(const std::vector<uint8_t>& program,
                              const std::vector<std::string>& sources,
                              const std::vector<std::string>& constants) {
    uint64_t hash = UINT64_C(14695981039346656037);
    const auto byte = [&](uint8_t value) { hash = (hash ^ value) * UINT64_C(1099511628211); };
    const auto length = [&](size_t value) {
        for (unsigned i = 0; i < 8; ++i) byte(static_cast<uint8_t>(uint64_t{value} >> (i * 8)));
    };
    length(program.size());
    for (uint8_t value : program) byte(value);
    for (const auto* trace : {&sources, &constants}) {
        length(trace->size());
        for (const auto& entry : *trace) {
            length(entry.size());
            for (unsigned char value : entry) byte(value);
        }
    }
    std::ostringstream text;
    text << std::hex << std::setfill('0') << std::setw(16) << hash;
    return text.str();
}

void LogTrace(Diagnostics& diagnostics, const std::string& name, const char* kind,
              const std::vector<std::string>& trace) {
    const size_t count = std::min(trace.size(), kMaxTraceLogEntries);
    for (size_t i = 0; i < count; ++i)
        diagnostics.Add("event=framework_layout_dependency name=" + name + " kind=" + kind +
                        " value=" + trace[i]);
    if (count < trace.size())
        diagnostics.Add("event=framework_layout_dependency_omitted name=" + name + " kind=" +
                        kind + " count=" + std::to_string(trace.size() - count));
}

bool ValidateOracle(const parcel_program::Program& program,
                    const MappedNativeParcelProgram& native, bool application_info,
                    const SerializedSample& sample, uint32_t* steps, std::string* error) {
    try {
        if (sample.writer_end < 0 || static_cast<size_t>(sample.writer_end) != sample.bytes.size())
            return Fail(error, "public writer returned an incomplete sample");
        ParcelMemoryReader reader(sample.bytes);
        const int32_t prefix = application_info ? 4 : 0;
        // A new Parcel cannot refer backwards to a previously squashed object.
        // Keep this wrapper word outside the compiled constructor body, exactly
        // as the incoming Binder adapter does when handling readSquashed.
        if (application_info && reader.i32() != 0)
            return Fail(error, "fresh ApplicationInfo writer emitted a nonzero squash offset");
        const auto result = parcel_program::RunProgram(program, reader);
        if (!result.complete) return Fail(error, result.error);
        if (reader.position() != sample.writer_end || result.consumed_bytes != sample.writer_end - prefix)
            return Fail(error, "native reader consumed " + std::to_string(reader.position()) +
                        " of " + std::to_string(sample.writer_end) + " public-writer bytes");
        std::unique_ptr<AParcel, decltype(&AParcel_delete)> parcel(AParcel_create(), &AParcel_delete);
        if (!parcel) return Fail(error, "creating NDK serializer oracle Parcel failed");
        if (!sample.bytes.empty() &&
            AParcel_unmarshal(parcel.get(), sample.bytes.data(), sample.bytes.size()) != STATUS_OK)
            return Fail(error, "unmarshalling Binder-free NDK serializer oracle failed");
        // unmarshal populates the buffer with writeInplace and leaves its cursor
        // at the end. Always reset explicitly before calling the generated DSO.
        if (AParcel_getDataSize(parcel.get()) != sample.writer_end ||
            AParcel_setDataPosition(parcel.get(), 0) != STATUS_OK)
            return Fail(error, "resetting NDK serializer oracle cursor failed");
        if (application_info) {
            int32_t squash = -1;
            if (AParcel_readInt32(parcel.get(), &squash) != STATUS_OK || squash != 0)
                return Fail(error, "invalid ApplicationInfo native oracle prefix");
        }
        const auto native_result = RunNativeParcel(native, parcel.get());
        if (!native_result.complete) return Fail(error, native_result.error);
        if (AParcel_getDataPosition(parcel.get()) != sample.writer_end ||
            native_result.consumed_bytes != result.consumed_bytes ||
            native_result.steps != result.steps ||
            native_result.registers.size() != result.registers.size() ||
            native_result.has_bounds != reader.has_bounds ||
            (reader.has_bounds &&
             (native_result.bounds.left != reader.bounds.left ||
              native_result.bounds.top != reader.bounds.top ||
              native_result.bounds.right != reader.bounds.right ||
              native_result.bounds.bottom != reader.bounds.bottom)))
            return Fail(error, "generated native reader disagrees with its pre-exec reference oracle");
        for (size_t i = 0; i < result.registers.size(); ++i) {
            const auto& a = result.registers[i];
            const auto& b = native_result.registers[i];
            if (a.number != b.number || a.length != b.length ||
                a.is_object != b.is_object || a.initialized != b.initialized)
                return Fail(error, "generated native reader register mismatch at " + std::to_string(i));
        }
        *steps = native_result.steps;
        return true;
    } catch (const std::exception& exception) {
        return Fail(error, exception.what());
    }
}

struct CompiledProbe {
    CompiledParcelReader reader;
    std::vector<uint8_t> encoding;
    std::vector<std::string> sources;
    std::vector<std::string> constants;
};

bool CompileProbe(backend::common::os::detail::DexCatalog& catalog, const ParcelCompileResolver& resolver,
                  const backend::common::os::detail::SnapshotMethod& method, SnapshotObjectId receiver, const char* name,
                  CompiledProbe* probe, std::string* error) {
    if (!CompileParcelReader(catalog, resolver, method, receiver, &probe->reader, error)) return false;
    probe->reader.program.name = name;
    if (!parcel_program::EncodeProgram(probe->reader.program, &probe->encoding, error) ||
        !NormalizeTrace(probe->reader.source_methods, &probe->sources, "DEX source methods", error) ||
        !NormalizeTrace(probe->reader.resolved_constants, &probe->constants, "resolved constants", error))
        return false;
    return !probe->sources.empty() || Fail(error, "compiled reader has no framework DEX source trace");
}

bool DiscoverOne(FrameworkSnapshot& snapshot, backend::common::os::detail::DexCatalog& catalog,
                 const ParcelCompileResolver& resolver, const backend::common::os::detail::SnapshotMethod& method,
                 const char* name, SnapshotObjectId actual, bool application_info,
                 NativeParcelProgram* program, Diagnostics& diagnostics, std::string* error) {
    const auto observer = diagnostics.observer();
    const std::string detail = " name=" + DiscoveryField(name);
    DiscoveryStage discovery(observer, "discover_layout", detail);
    std::string descriptor;
    std::string reason;
    DiscoveryStage actual_stage(observer, "actual_object", detail);
    if (!snapshot.ObjectDescriptor(actual, &descriptor, &reason))
        return Fail(error, std::string(name) + " actual object: " + reason);
    actual_stage.Finish(" class=" + DiscoveryField(descriptor));
    SnapshotObjectId defaults = 0;
    SnapshotObjectId copy = 0;
    DiscoveryStage default_stage(observer, "default_object", detail);
    if (!snapshot.CreateDefaultObject(descriptor, &defaults, &reason))
        return Fail(error, std::string(name) + " default probe: " + reason);
    default_stage.Finish();
    DiscoveryStage copy_stage(observer, "copy_object", detail);
    if (!snapshot.CreateCopyObject(actual, &copy, &reason))
        return Fail(error, std::string(name) + " copy probe: " + reason);
    copy_stage.Finish();
    const std::array<std::pair<const char*, SnapshotObjectId>, 3> objects{{
        {"actual", actual}, {"default", defaults}, {"copy", copy},
    }};
    CompiledProbe reference;
    NativeParcelProgram native_program;
    MappedNativeParcelProgram native_mapping;
    for (size_t i = 0; i < objects.size(); ++i) {
        const auto& object = objects[i];
        const std::string phase = std::string(name) + " " + object.first + " probe";
        const std::string probe_detail = detail + " probe=" + object.first;
        CompiledProbe candidate;
        DiscoveryStage compile_stage(observer, "compile_probe", probe_detail);
        if (!CompileProbe(catalog, resolver, method, object.second, name, &candidate, &reason))
            return Fail(error, phase + " compile: " + reason);
        compile_stage.Finish(" instructions=" + std::to_string(candidate.reader.program.instructions.size()));
        if (i == 0) {
            reference = std::move(candidate);
            DiscoveryStage native_stage(observer, "llvm_native_generation", probe_detail);
            if (!CompileNativeParcel(reference.reader.program, &native_program, &reason))
                return Fail(error, phase + " native compilation: " + reason);
            native_stage.Finish(" bytes=" + std::to_string(native_program.code.size()));
            DiscoveryStage mapping_stage(observer, "native_mapping", probe_detail +
                " kind=elf_dso module=" + DiscoveryField(native_program.module_name));
            if (!native_mapping.Load(native_program, &reason))
                return Fail(error, phase + " native compilation: " + reason);
            mapping_stage.Finish(" fd=" + std::to_string(NativeParcelFileDescriptor(native_mapping.program())));
        } else {
            if (candidate.encoding != reference.encoding)
                return Fail(error, phase + " changes the native reader program; instance-specific specialization is unsupported");
            if (candidate.sources != reference.sources || candidate.constants != reference.constants)
                return Fail(error, phase + " changes resolved framework gates or helper dependencies");
        }
        SerializedSample sample;
        DiscoveryStage serialize_stage(observer, "serialize_probe", probe_detail);
        if (!snapshot.Serialize(object.second, &sample, &reason))
            return Fail(error, phase + " serialize: " + reason);
        serialize_stage.Finish(" bytes=" + std::to_string(sample.bytes.size()));
        if (sample.runtime_descriptor != descriptor)
            return Fail(error, phase + " changed the concrete validation class");
        uint32_t steps = 0;
        DiscoveryStage oracle_stage(observer, "validate_oracle", probe_detail);
        if (!ValidateOracle(reference.reader.program, native_mapping, application_info, sample, &steps, &reason))
            return Fail(error, phase + " validate: " + reason);
        oracle_stage.Finish(" steps=" + std::to_string(steps));
        diagnostics.Add("event=framework_layout_probe name=" + std::string(name) + " probe=" +
                        object.first + " class=" + descriptor + " bytes=" +
                        std::to_string(sample.bytes.size()) + " steps=" + std::to_string(steps) +
                        " result=exact native_reference=equal");
    }
    const std::string fingerprint = SchemaFingerprint(reference.encoding, reference.sources, reference.constants);
    diagnostics.Add("event=framework_layout_compiled name=" + std::string(name) +
                    " schema_fnv1a64=" + fingerprint +
                    " instructions=" + std::to_string(reference.reader.program.instructions.size()) +
                    " registers=" + std::to_string(reference.reader.program.register_count) +
                    " native_bytes=" + std::to_string(native_program.code.size()) +
                    " sources=" + std::to_string(reference.sources.size()) +
                    " dependencies=" + std::to_string(reference.constants.size()) + " probes=3");
    LogTrace(diagnostics, name, "source", reference.sources);
    LogTrace(diagnostics, name, "constant", reference.constants);
    // Keep the exact sealed file whose loaded entrypoint passed all probes.
    // Its shared owner outlives this temporary loader handle and survives until exec.
    *program = native_mapping.program();
    return true;
}

}  // namespace

bool DiscoverFrameworkLayouts(JNIEnv* env, jobject context, NativeParcelLayouts* layouts,
                              std::vector<std::string>* output, std::string* error,
                              DiscoveryObserver observer) {
    if (!env || !context || !layouts) return Fail(error, "framework discovery requires JNI Context and output");
    *layouts = {};
    if (error) error->clear();
    Diagnostics diagnostics(output, std::move(observer));
    const auto progress = diagnostics.observer();
    DiscoveryStage discovery_stage(progress, "discovery");
    diagnostics.Add("event=framework_layout_discovery scope=ApplicationInfo,Configuration phase=before_exec");
    try {
        FrameworkSnapshot snapshot(env, progress);
        std::string reason;
        DiscoveryStage initialize_stage(progress, "snapshot_initialize");
        if (!snapshot.Initialize(context, &reason)) return Fail(error, "framework snapshot: " + reason);
        initialize_stage.Finish();
        BootClasspath boot;
        DiscoveryStage classpath_stage(progress, "bootclasspath");
        if (!snapshot.DiscoverBootClasspath(&boot, &reason)) return Fail(error, "framework boot classpath: " + reason);
        classpath_stage.Finish(" entries=" + std::to_string(boot.entries.size()));
        diagnostics.Add("event=framework_layout_classpath source=" + boot.source +
                        " entries=" + std::to_string(boot.entries.size()));

        backend::common::os::detail::DexCatalog catalog;
        // A failed or successful lookup is scanned at most once. The catalog's
        // requested-class mode caches retained units but activates only the
        // requested definition, preserving actual boot-path shadowing rules.
        std::map<std::string, std::string> class_attempts;
        size_t archive_scans = 0;
        size_t image_visits = 0;
        catalog.set_class_loader([&](std::string_view requested_owner) -> backend::common::os::detail::DexCatalog::Result<void> {
            const std::string owner(requested_owner);
            const auto prior = class_attempts.find(owner);
            if (prior != class_attempts.end()) {
                if (prior->second.empty()) return {};
                return std::unexpected(prior->second);
            }
            if (class_attempts.size() >= kMaxClassRequests)
                return std::unexpected("framework class request limit reached while resolving " + owner);
            DiscoveryStage class_stage(progress, "class_lookup", " owner=" + DiscoveryField(owner));
            auto attempt = class_attempts.emplace(owner, "class scan incomplete: " + owner).first;
            for (const auto& archive : boot.entries) {
                ++archive_scans;
                const std::string archive_detail = " owner=" + DiscoveryField(owner) +
                    " source=" + DiscoveryField(archive);
                DiscoveryStage archive_stage(progress, "archive_scan", archive_detail);
                bool found = false;
                std::string scan_error;
                const bool scanned = snapshot.VisitDexEntries(archive,
                    [&](const backend::common::os::detail::DexImage& image, std::string* parse_error) {
                        ++image_visits;
                        DiscoveryStage parse_stage(progress, "dex_parse", " parser=aosp owner=" + DiscoveryField(owner) +
                            " source=" + DiscoveryField(image.source_path + "!/" + image.entry_name) +
                            " bytes=" + std::to_string(image.bytes.size()));
                        auto added = catalog.add_image(image, owner);
                        if (!added) {
                            if (parse_error) *parse_error = std::move(added.error());
                            return DexVisitResult::Error;
                        }
                        found = *added;
                        parse_stage.Finish(std::string(" found=") + (found ? "true" : "false"));
                        if (!found) return DexVisitResult::Continue;
                        diagnostics.Add("event=framework_layout_class class=" + owner +
                                        " source=" + image.source_path + "!/" + image.entry_name);
                        return DexVisitResult::Stop;
                    }, &scan_error, owner);
                if (!scanned) {
                    attempt->second = "cannot resolve " + owner + " from " + archive + ": " + scan_error;
                    return std::unexpected(attempt->second);
                }
                if (found) {
                    attempt->second.clear();
                    return {};
                }
            }
            attempt->second = "installed boot classpath has no readable DEX definition for " + owner +
                              "; stripped or unavailable framework bytecode cannot be compiled";
            return std::unexpected(attempt->second);
        });

        ParcelCompileResolver resolver;
        resolver.read_field = [&](const backend::common::os::detail::SnapshotField& field, SnapshotObjectId receiver,
                                  SnapshotValue* value, std::string* read_error) {
            return snapshot.ReadField(field, receiver, value, read_error);
        };
        resolver.read_static = [&](const backend::common::os::detail::SnapshotMethod& method, SnapshotValue* value,
                                   std::string* read_error) {
            return snapshot.ReadStaticPrimitive(method, value, read_error);
        };
        resolver.resolve_class = [&](const backend::common::os::detail::SnapshotMethod& context, const std::string& descriptor,
                                     SnapshotMetadata* value, std::string* read_error) {
            return snapshot.ResolveClassLiteral(context, descriptor, value, read_error);
        };
        resolver.read_class_metadata = [&](SnapshotObjectId receiver, const backend::common::os::detail::SnapshotMethod& method,
                                           SnapshotMetadata* value, std::string* read_error) {
            return snapshot.ReadClassMetadata(receiver, method, value, read_error);
        };
        resolver.resolve_virtual = [&](SnapshotObjectId receiver, const backend::common::os::detail::SnapshotMethod& method,
                                       backend::common::os::detail::SnapshotMethod* resolved, std::string* resolve_error) {
            return snapshot.ResolveVirtualMethod(receiver, method, resolved, resolve_error);
        };

        NativeParcelLayouts discovered;
        if (!DiscoverOne(snapshot, catalog, resolver,
                         {"Landroid/content/pm/ApplicationInfo;", "<init>", "(Landroid/os/Parcel;)V"},
                         kApplicationInfoLayoutName, snapshot.application_info(), true,
                         &discovered.application_info, diagnostics, &reason) ||
            !DiscoverOne(snapshot, catalog, resolver,
                         {"Landroid/content/res/Configuration;", "readFromParcel", "(Landroid/os/Parcel;)V"},
                         kConfigurationLayoutName, snapshot.configuration(), false,
                         &discovered.configuration, diagnostics, &reason))
            return Fail(error, "framework discovery: " + reason);

        std::vector<uint8_t> encoded;
        DiscoveryStage handoff_stage(progress, "layout_handoff_encode");
        if (!EncodeNativeParcelLayouts(discovered, &encoded, &reason))
            return Fail(error, "framework layout handoff validation: " + reason);
        handoff_stage.Finish(" bytes=" + std::to_string(encoded.size()));
        diagnostics.Add("event=framework_layout_discovery result=validated layouts=2 probes=6"
                        " encoded_bytes=" + std::to_string(encoded.size()) +
                        " retained_dex=" + std::to_string(catalog.retained_images()) +
                        " retained_bytes=" + std::to_string(catalog.retained_bytes()) +
                        " class_requests=" + std::to_string(class_attempts.size()) +
                        " archive_scans=" + std::to_string(archive_scans) +
                        " image_visits=" + std::to_string(image_visits));
        *layouts = std::move(discovered);
        return true;
    } catch (const std::exception& exception) {
        return Fail(error, std::string("framework discovery failed before exec: ") + exception.what());
    }
}

}  // namespace backend::android17::os::detail
