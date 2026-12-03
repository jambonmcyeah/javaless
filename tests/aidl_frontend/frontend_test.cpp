#include "tools/aidl_frontend/frontend.hpp"

#include <array>
#include <concepts>
#include <cstdio>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace {

int checks = 0;
int failures = 0;

bool check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
    return condition;
}

std::expected<jl::tools::aidl::Schema, jl::tools::aidl::LoadError> load(
    std::string_view root, std::string_view input) noexcept {
    const std::array includes{std::string{root}};
    const std::array inputs{std::string{root} + "/" + std::string{input}};
    return jl::tools::aidl::load_schema(inputs, includes);
}

const AidlMethod* method(const AidlDefinedType& type, std::string_view name) noexcept {
    for (const auto& candidate : type.GetMethods()) {
        if (candidate->GetName() == name) return candidate.get();
    }
    return nullptr;
}

void android_versions() noexcept {
    auto android16 = load("tests/aidl/android16", "android/os/IServiceManager.aidl");
    auto android17 = load("tests/aidl/android17", "android/os/IServiceManager.aidl");
    if (!check(android16.has_value(), "real Android 16 closure validates") ||
        !check(android17.has_value(), "real Android 17 closure validates")) return;
    check(android16->types().AllDocuments().size() == 7, "Android 16 imports resolve all seven documents");
    check(android17->types().AllDocuments().size() == 7, "Android 17 imports resolve all seven documents");
    check(android16->roots().size() == 1 && android17->roots().size() == 1, "imports are not reported as root inputs");
    const auto* interface16 = android16->types().TryGetDefinedType("android.os.IServiceManager");
    const auto* interface17 = android17->types().TryGetDefinedType("android.os.IServiceManager");
    if (!check(interface16 && interface17, "canonical service interfaces are available")) return;
    check(interface16->AsInterface() && interface17->AsInterface(), "both versions retain interface AST nodes");
    check(method(*interface16, "checkServiceAccess") == nullptr, "Android 16 does not acquire a newer method");
    const auto* access17 = method(*interface17, "checkServiceAccess");
    if (check(access17 != nullptr, "Android 17 contains checkServiceAccess")) {
        check(access17->GetId() == 16, "AOSP assigns the Android 17 method ID");
        check(access17->GetArguments().size() == 3, "Android 17 method arguments remain resolved");
        check(access17->GetArguments().front()->GetType().GetName() == "android.os.IServiceManager.CallerContext",
              "nested type reference is canonically resolved");
    }
    check(android16->types().TryGetDefinedType("android.os.IServiceManager.CallerContext") == nullptr,
          "older schema has no synthetic nested record");
    const auto* caller = android17->types().TryGetDefinedType("android.os.IServiceManager.CallerContext");
    if (check(caller != nullptr, "newer schema exposes the actual nested record")) {
        check(caller->AsStructuredParcelable() != nullptr, "nested record remains a structured Parcelable");
        check(caller->GetFields().size() == 3, "nested record fields are parsed from AIDL");
    }
    const auto* document = android17->roots().front();
    auto moved = std::move(*android17);
    check(moved.roots().front() == document, "moving Schema preserves document addresses");
    check(moved.types().TryGetDefinedType("android.os.IServiceManager") == interface17,
          "moving Schema preserves type addresses");
    check(interface16->GetCanonicalName() == "android.os.IServiceManager", "a second load does not invalidate the first schema");
}

void resolved_syntax() noexcept {
    auto schema = load("tests/aidl/fixtures/positive", "jl/fixture/IExercise.aidl");
    if (!check(schema.has_value(), "structured synthetic input validates")) return;
    check(schema->types().AllDocuments().size() == 4, "transitive structured imports are loaded");
    const auto* exercise = schema->types().TryGetDefinedType("jl.fixture.IExercise");
    const auto* packet = schema->types().TryGetDefinedType("jl.fixture.Packet");
    const auto* mode = schema->types().TryGetDefinedType("jl.fixture.Mode");
    const auto* choice = schema->types().TryGetDefinedType("jl.fixture.PayloadChoice");
    if (!check(exercise && packet && mode && choice, "all canonical synthetic types resolve")) return;
    check(packet->AsStructuredParcelable() != nullptr, "structured Parcelable classification survives validation");
    check(packet->GetFields().size() == 9, "all actual structured fields survive validation");
    check(mode->AsEnumDeclaration() != nullptr, "enum classification survives validation");
    check(choice->AsUnionDeclaration() != nullptr, "union classification survives validation");
    check(choice->GetFields().size() == 3, "union members survive validation");
    const auto* exchange = method(*exercise, "exchange");
    if (check(exchange != nullptr, "direction fixture is present")) {
        check(exchange->GetId() == 7, "explicit method ID is retained");
        const auto& args = exchange->GetArguments();
        if (check(args.size() == 3, "in/out/inout argument count is retained")) {
            check(args[0]->GetDirection() == AidlArgument::IN_DIR, "in is a logical input");
            check(args[1]->GetDirection() == AidlArgument::OUT_DIR, "out is a logical output");
            check(args[2]->GetDirection() == AidlArgument::INOUT_DIR, "inout is distinct from either direction");
        }
        check(exchange->GetInArguments().size() == 2 && exchange->GetOutArguments().size() == 2,
              "AOSP computes both direction views including inout");
    }
    const auto* describe = method(*exercise, "describe");
    if (check(describe != nullptr, "nullable return fixture is present")) {
        check(describe->GetType().IsNullable(), "nullable return annotation is retained");
        check(describe->GetArguments().front()->GetType().IsNullable(), "nullable structured argument is retained");
    }
    const auto* notify = method(*exercise, "notifySamples");
    if (check(notify != nullptr, "oneway array fixture is present")) {
        check(notify->IsOneway() && notify->GetId() == 12, "oneway and explicit ID are retained");
        const auto& array = notify->GetArguments().front()->GetType();
        check(array.IsNullable() && array.IsDynamicArray() && array.GetName() == "int", "nullable array shape is retained");
    }
    auto opaque = load("tests/aidl/fixtures/opaque", "jl/fixture/IOpaqueCarrier.aidl");
    if (!check(opaque.has_value(), "Java validation accepts declaration-only Parcelable inputs")) return;
    const auto* payload = opaque->types().TryGetDefinedType("jl.fixture.OpaquePayload");
    if (check(payload != nullptr, "opaque imported declaration is present")) {
        check(payload->AsUnstructuredParcelable() != nullptr, "opaque declaration is not relabeled structured");
        check(payload->GetFields().empty(), "no field layout is invented for opaque Parcelable");
    }
}

void invalid_inputs() noexcept {
    const std::array<std::string, 0> none{};
    const auto empty = jl::tools::aidl::load_schema(none, none);
    check(!empty && empty.error().code == jl::tools::aidl::LoadErrorCode::invalid_arguments(),
          "no input returns explicit argument error");
    const std::array invalid{std::string{"bad\0path", 8}};
    const auto nul = jl::tools::aidl::load_schema(invalid, none);
    check(!nul && nul.error().code == jl::tools::aidl::LoadErrorCode::invalid_arguments(),
          "embedded NUL cannot truncate the input path");
    const auto missing = load("tests/aidl/fixtures/positive", "jl/fixture/Missing.aidl");
    check(!missing && missing.error().code == jl::tools::aidl::LoadErrorCode::invalid_source(),
          "missing file is a recoverable source error");
    for (const auto name : {"IBadType", "IDuplicateIds", "INullablePrimitive", "IUnresolvedImport"}) {
        const auto invalid_schema = load("tests/aidl/fixtures/negative",
                                        std::string{"jl/fixture/invalid/"} + name + ".aidl");
        check(!invalid_schema && invalid_schema.error().code == jl::tools::aidl::LoadErrorCode::invalid_source(),
              name);
    }
    const auto valid_after_error = load("tests/aidl/fixtures/positive", "jl/fixture/IExercise.aidl");
    check(valid_after_error.has_value(), "a rejected load does not poison subsequent upstream diagnostics");
}

void multiple_roots() noexcept {
    const std::array includes{std::string{"tests/aidl/fixtures/positive"}};
    const std::array inputs{
        std::string{"tests/aidl/fixtures/positive/jl/fixture/IExercise.aidl"},
        std::string{"tests/aidl/fixtures/positive/jl/fixture/Packet.aidl"}};
    const auto schema = jl::tools::aidl::load_schema(inputs, includes);
    if (!check(schema.has_value(), "a previously imported type can also be an explicit root")) return;
    check(schema->roots().size() == 2, "both requested roots are retained in caller order");
    check(schema->types().AllDocuments().size() == 4, "shared imports are owned exactly once");
    check(schema->roots()[1]->DefinedTypes().front().get() ==
              schema->types().TryGetDefinedType("jl.fixture.Packet"),
          "root and import views refer to the same AST object");
}

void complete_import_closure() noexcept {
    const auto invalid = load("tests/aidl/fixtures/import_validation", "jl/imports/IImports.aidl");
    check(!invalid && invalid.error().code == jl::tools::aidl::LoadErrorCode::invalid_source() &&
          invalid.error().input.ends_with("jl/imports/Broken.aidl"),
          "an unused imported declaration is fully validated with its own source diagnostic");
    const auto valid = load("tests/aidl/android16", "android/os/IServiceManager.aidl");
    if (!check(valid.has_value(), "valid import closure loads after an invalid import")) return;
    const auto* tag = valid->types().TryGetDefinedType("android.os.Service.Tag");
    if (!check(tag && tag->AsEnumDeclaration(), "imported union retains its synthesized tag enum")) return;
    const auto& enumerators = tag->AsEnumDeclaration()->GetEnumerators();
    if (!check(enumerators.size() == 2, "tag enum has both imported union alternatives")) return;
    for (std::size_t index = 0; index < enumerators.size(); ++index) {
        const auto* value = enumerators[index]->GetValue();
        check(value && value->Evaluate() && value->EvaluatedValue<std::int64_t>() ==
                  static_cast<std::int64_t>(index),
              "imported synthesized enum expressions are resolved before AST consumption");
    }
    check(valid->roots().size() == 1 && valid->types().AllDocuments().size() == 7,
          "validating the import closure preserves caller roots and document ownership");
}

static_assert(!std::default_initializable<jl::tools::aidl::LoadErrorCode>);
static_assert(!std::constructible_from<jl::tools::aidl::LoadErrorCode, int>);
static_assert(!std::copy_constructible<jl::tools::aidl::Schema>);
static_assert(std::is_nothrow_move_constructible_v<jl::tools::aidl::Schema>);
static_assert(std::is_nothrow_move_assignable_v<jl::tools::aidl::Schema>);

} // namespace

int main() noexcept {
    android_versions();
    resolved_syntax();
    invalid_inputs();
    multiple_roots();
    complete_import_closure();
    std::printf("AIDL frontend: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
