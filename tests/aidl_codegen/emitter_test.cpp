#include "tools/aidl_codegen/emitter.hpp"
#include "tests/aidl_codegen/target.hpp"
#include "backend/android17/os/bootstrap/codec_target.hpp"
#include "tools/aidl_codegen/normalize.hpp"
#include "tools/aidl_frontend/frontend.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

namespace {
namespace cg = tools::aidl::codegen;

struct SecondTarget : tests::aidl::codegen::FixtureTarget {
    static constexpr cg::TargetIdentity identity() noexcept {
        return {"second-fixture-v1", "second_fixture::generated", 1};
    }
};

struct InvalidNamespaceTarget : tests::aidl::codegen::FixtureTarget {
    static constexpr cg::TargetIdentity identity() noexcept { return {"invalid", "bad;namespace", 1}; }
};

struct NamespaceTarget : tests::aidl::codegen::FixtureTarget {
    inline static std::string_view name;
    static cg::TargetIdentity identity() noexcept { return {"namespace-fixture", name, 1}; }
};

struct UnknownAbiTarget : tests::aidl::codegen::FixtureTarget {
    static constexpr cg::TargetIdentity identity() noexcept { return {"unknown", "fixture", 999}; }
};

struct ThrowingTarget : tests::aidl::codegen::FixtureTarget {
    static cg::TargetIdentity identity();
};

struct WrongErrorTarget : tests::aidl::codegen::FixtureTarget {
    static std::expected<void, int> validate(const cg::Model&, const cg::EmitOptions&) noexcept;
};

static_assert(cg::GenerationTarget<SecondTarget>);
static_assert(!cg::GenerationTarget<int>);
static_assert(!cg::GenerationTarget<ThrowingTarget>);
static_assert(!cg::GenerationTarget<WrongErrorTarget>);

int checks = 0;
int failures = 0;

bool check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
    return condition;
}

std::optional<cg::Model> load(std::string_view root, std::string_view path) noexcept {
    const std::array roots{std::string{root}};
    const std::array paths{std::string{root} + "/" + std::string{path}};
    const auto schema = tools::aidl::load_schema(paths, roots);
    if (!check(schema.has_value(), "fixture resolves through the real AOSP frontend")) return {};
    cg::SourceSet sources;
    sources.platform = "test-platform";
    sources.revision = "fixture-revision";
    sources.frontend_revision = "9a94664f74536bf28010207fd1804b04c6435e2c";
    auto model = cg::normalize(*schema, std::move(sources));
    if (!check(model.has_value(), "fixture normalizes before emission")) return {};
    return std::move(*model);
}

void ordinary_outputs() noexcept {
    auto model = load("tests/aidl/fixtures/positive", "jl/fixture/IExercise.aidl");
    if (!model) return;
    const cg::EmitOptions options{.unit = "exercise", .c_header = "exercise.h"};
    const auto generated = cg::emit<tests::aidl::codegen::FixtureTarget>(*model, options);
    if (!check(generated.has_value(), "scalar, nullable, arrays, enums and union schema emits")) return;
    const auto again = cg::emit<tests::aidl::codegen::FixtureTarget>(*model, options);
    check(again && generated->c_header == again->c_header && generated->cpp_header == again->cpp_header &&
          generated->llvm_header == again->llvm_header && generated->schema_id == again->schema_id,
          "all outputs and SHA-256 identity are deterministic");
    check(generated->schema_id.size() == 64 && std::ranges::all_of(generated->schema_id, [](char c) noexcept {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    }), "schema identity is a full lowercase SHA-256 digest");
    check(generated->cpp_header.find("std::expected<") != std::string::npos &&
          generated->cpp_header.find("call.invoke(entry, value,") != std::string::npos,
          "typed C++ wrappers invoke the constrained call component");
    check(generated->cpp_header.find("template<backend::contracts::os::Codec::Invocation<") != std::string::npos &&
          generated->cpp_header.find("native_handle") == std::string::npos &&
          generated->cpp_header.find("check_call_status") == std::string::npos,
          "generated calls consume the concept instead of a private backend helper");
    check(generated->c_header.find("sdk/os/codec_abi.h") != std::string::npos &&
          generated->cpp_header.find("backend/android17/") == std::string::npos &&
          generated->llvm_header.find("backend/common/os/bootstrap/codec_schema.hpp") != std::string::npos &&
          generated->llvm_header.find("backend/android17/") == std::string::npos,
          "frontend ABI and shared LLVM metadata have no Android 17 implementation dependency");
    const auto second = cg::emit<SecondTarget>(*model, options);
    check(second && second->cpp_header.find("namespace second_fixture::generated::") != std::string::npos &&
          second->llvm_header.find("namespace second_fixture::generated::") != std::string::npos &&
          second->schema_id != generated->schema_id,
          "an independent target selects namespaces and participates in schema identity");
    check(!cg::emit<InvalidNamespaceTarget>(*model, options) && !cg::emit<UnknownAbiTarget>(*model, options),
          "unsafe target namespaces and unsupported ABIs fail before generation");
    for (const auto name : {"class", "fixture::template", "_private", "fixture::__detail",
            "fixture::_Reserved", "fixture::has__reserve", "std", "std::codec", "std26",
            "fixture::::codec", "fixture::", "module", "concept", "co_await", "contract_assert"}) {
        NamespaceTarget::name = name;
        check(!cg::emit<NamespaceTarget>(*model, options),
              "keywords, reserved identifiers and empty namespace components fail before generation");
    }
    check(!cg::emit<backend::android17::os::detail::CodecTarget>(*model, options),
          "Android 17 target rejects a different declared source platform");
    auto versioned = *model;
    versioned.sources.platform = "android17";
    const auto android17 = cg::emit<backend::android17::os::detail::CodecTarget>(versioned, options);
    check(android17 && android17->cpp_header.find("namespace backend::android17::os::generated::") != std::string::npos,
          "Android 17 output namespace comes only from its selected adapter");
    versioned.sources.frontend_revision = "unreviewed-frontend";
    check(!cg::emit<backend::android17::os::detail::CodecTarget>(versioned, options),
          "versioned adapter rejects unreviewed frontend semantics");
    check(generated->cpp_header.find("codec_v1_reset") == std::string::npos,
          "wrappers preserve earlier decoded input storage until explicit reset");
    check(generated->c_header.find("nnotifySamples_read_request") != std::string::npos &&
          generated->c_header.find("nnotifySamples_write_request") != std::string::npos &&
          generated->c_header.find("nnotifySamples_read_reply") == std::string::npos &&
          generated->c_header.find("nnotifySamples_write_reply") == std::string::npos,
          "oneway emits both request directions and no reply path");
    check(generated->llvm_header.find("offsetof(") != std::string::npos &&
          generated->llvm_header.find("build_codec_llvm_bindings") != std::string::npos,
          "generated bindings validate actual compiled C layouts through LLVM");
    auto changed = *model;
    changed.sources.revision += "-changed";
    const auto revision = cg::emit<tests::aidl::codegen::FixtureTarget>(changed, options);
    check(revision && revision->schema_id != generated->schema_id, "source revision is part of schema identity");
    changed = *model;
    auto interface = std::ranges::find(changed.declarations, "jl.fixture.IExercise", &cg::Declaration::canonical_name);
    interface->methods.front().aidl_id += 1;
    const auto method = cg::emit<tests::aidl::codegen::FixtureTarget>(changed, options);
    check(method && method->schema_id != generated->schema_id, "source method IDs are part of schema identity");
    changed = *model;
    auto packet = std::ranges::find(changed.declarations, "jl.fixture.Packet", &cg::Declaration::canonical_name);
    packet->fields[0].default_value->expression = "42";
    const auto defaults = cg::emit<tests::aidl::codegen::FixtureTarget>(changed, options);
    check(defaults && defaults->schema_id != generated->schema_id, "field defaults are part of schema identity");
    const auto collision_a = cg::emit<tests::aidl::codegen::FixtureTarget>(*model, {.unit = "a.b", .c_header = "a.h"});
    const auto collision_b = cg::emit<tests::aidl::codegen::FixtureTarget>(*model, {.unit = "a_2eb", .c_header = "a.h"});
    check(collision_a && collision_b && collision_a->c_header != collision_b->c_header,
          "symbol encoding preserves punctuation and underscore identity");
    check(!cg::emit<tests::aidl::codegen::FixtureTarget>(*model, {.unit = {}, .c_header = "bad.h"}), "empty generation unit is rejected");
    check(!cg::emit<tests::aidl::codegen::FixtureTarget>(*model, {.unit = "ok", .c_header = "bad\".h"}), "unsafe include spelling is rejected");
    changed = *model;
    packet = std::ranges::find(changed.declarations, "jl.fixture.Packet", &cg::Declaration::canonical_name);
    packet->fields.push_back(packet->fields.front());
    const auto duplicate = cg::emit<tests::aidl::codegen::FixtureTarget>(changed, options);
    check(!duplicate && duplicate.error().code == cg::EmitErrorCode::invalid_model(),
          "duplicate semantic fields fail before C output is produced");
    changed = *model;
    packet = std::ranges::find(changed.declarations, "jl.fixture.Packet", &cg::Declaration::canonical_name);
    const auto own_index = static_cast<std::size_t>(packet - changed.declarations.begin());
    cg::TypeUse self;
    self.canonical_name = packet->canonical_name;
    self.builtin = cg::BuiltinKind::defined;
    self.declaration = own_index;
    self.java_descriptor = packet->java_class_descriptor;
    packet->fields.front().type = std::move(self);
    const auto cycle = cg::emit<tests::aidl::codegen::FixtureTarget>(changed, options);
    check(!cycle && cycle.error().code == cg::EmitErrorCode::recursive_value(),
          "recursive values are rejected instead of producing incomplete C layouts");
    packet->fields.front().type.nullable = true;
    const auto pointer_cycle = cg::emit<tests::aidl::codegen::FixtureTarget>(changed, options);
    check(pointer_cycle.has_value(), "nullable recursive reference has a finite pointer ABI");
}

void source_versions() noexcept {
    const auto older = load("tests/aidl/android16", "android/os/IServiceManager.aidl");
    const auto newer = load("tests/aidl/android17", "android/os/IServiceManager.aidl");
    if (!older || !newer) return;
    const cg::EmitOptions options{.unit = "service", .c_header = "service.h"};
    const auto a = cg::emit<tests::aidl::codegen::FixtureTarget>(*older, options);
    const auto b = cg::emit<tests::aidl::codegen::FixtureTarget>(*newer, options);
    check(a && b, "real Android 16 and 17 service closures both emit");
    if (!a || !b) return;
    check(a->schema_id != b->schema_id, "genuine platform API differences have distinct identities");
    check(a->c_header.find("checkServiceAccess") == std::string::npos &&
          b->c_header.find("checkServiceAccess") != std::string::npos,
          "generated service calls preserve actual platform differences");
    check(b->llvm_header.find("IServiceManager$CallerContext") != std::string::npos,
          "nested Java class identity is preserved in generated bindings");
}

void external_projection() noexcept {
    auto model = load("tests/aidl/fixtures/opaque", "jl/fixture/IOpaqueCarrier.aidl");
    if (!model) return;
    cg::EmitOptions options{.unit = "opaque", .c_header = "opaque.h"};
    const auto absent = cg::emit<tests::aidl::codegen::FixtureTarget>(*model, options);
    check(!absent && absent.error().code == cg::EmitErrorCode::external_schema_required(),
          "declaration-only fields are never invented");
    options.allow_external_codecs = true;
    const auto opaque = cg::emit<tests::aidl::codegen::FixtureTarget>(*model, options);
    check(opaque && opaque->c_header.find("_opaque*") != std::string::npos &&
          opaque->c_header.find("OpaquePayload_read_value") == std::string::npos,
          "explicit unresolved external codec emits a typed opaque requirement without an empty codec");
    options.allow_external_codecs = false;
    const auto* declaration = model->find("jl.fixture.OpaquePayload");
    if (!check(declaration != nullptr, "opaque identity exists")) return;
    cg::Field count;
    count.name = "count";
    count.type.canonical_name = "int";
    count.type.builtin = cg::BuiltinKind::integer;
    count.type.java_descriptor = "I";
    cg::SourceSet evidence;
    evidence.platform = "fixture";
    evidence.revision = "reference-dex-v1";
    evidence.inputs.push_back({"reference.dex", std::string(64, 'a')});
    options.semantic_records.push_back({declaration->canonical_name, declaration->java_class_descriptor,
                                       {count}, evidence, false});
    const auto projection = cg::emit<tests::aidl::codegen::FixtureTarget>(*model, options);
    check(projection && projection->c_header.find("f_ncount") != std::string::npos &&
          projection->c_header.find("OpaquePayload_read_value") != std::string::npos,
          "explicit provenance-backed semantic projection emits real typed read/write records");
    options.semantic_records.front().sources.inputs.front().content_id[0] = 'b';
    const auto revised = cg::emit<tests::aidl::codegen::FixtureTarget>(*model, options);
    check(revised && projection && revised->schema_id != projection->schema_id,
          "semantic reference DEX identity participates in the generated schema hash");
    options.semantic_records.front().java_class_descriptor = "Lwrong/Class;";
    check(!cg::emit<tests::aidl::codegen::FixtureTarget>(*model, options), "projection cannot silently rename the declared Java identity");
    options.semantic_records.front().java_class_descriptor = declaration->java_class_descriptor;
    options.semantic_records.front().sources.inputs.clear();
    check(!cg::emit<tests::aidl::codegen::FixtureTarget>(*model, options), "projection without source identity is rejected");
}

} // namespace

int main() noexcept {
    ordinary_outputs();
    source_versions();
    external_projection();
    std::printf("AIDL emitter: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
