#include "tools/aidl_codegen/normalize.hpp"

#include "tools/aidl_frontend/frontend.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace {

namespace aidl = jl::tools::aidl;
namespace cg = aidl::codegen;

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

[[nodiscard]] std::expected<aidl::Schema, aidl::LoadError> load(
    std::string_view root, std::string_view input) noexcept {
    const std::array includes{std::string{root}};
    const std::array inputs{std::string{root} + "/" + std::string{input}};
    return aidl::load_schema(inputs, includes);
}

std::optional<cg::Model> load_model(std::string_view root, std::string_view input,
                                  cg::SourceSet sources = {}) noexcept {
    const auto schema = load(root, input);
    if (!check(schema.has_value(), "normalization input loads through real AOSP frontend")) return {};
    auto model = cg::normalize(*schema, std::move(sources));
    if (!check(model.has_value(), "resolved AOSP schema normalizes")) {
        std::fprintf(stderr, "%s %s: %s\n", model.error().declaration.c_str(),
                     model.error().member.c_str(), model.error().message.c_str());
        return {};
    }
    // Schema is destroyed before callers inspect these owning values.
    return std::move(*model);
}

const cg::Method* method(const cg::Declaration& type, std::string_view name) noexcept {
    for (const auto& candidate : type.methods) if (candidate.name == name) return &candidate;
    return nullptr;
}

const cg::Field* field(const cg::Declaration& type, std::string_view name) noexcept {
    for (const auto& candidate : type.fields) if (candidate.name == name) return &candidate;
    return nullptr;
}

const cg::Annotation* annotation(const std::vector<cg::Annotation>& values,
                                 std::string_view name) noexcept {
    for (const auto& candidate : values) if (candidate.name == name) return &candidate;
    return nullptr;
}

bool integer(const cg::Constant& value, std::int64_t expected) noexcept {
    const auto* scalar = std::get_if<std::int64_t>(&value.scalar);
    return scalar && *scalar == expected;
}

void android_versions() noexcept {
    auto older = load_model("tests/aidl/android16", "android/os/IServiceManager.aidl");
    auto newer = load_model("tests/aidl/android17", "android/os/IServiceManager.aidl");
    if (!older || !newer) return;
    const auto* service16 = older->find("android.os.IServiceManager");
    const auto* service17 = newer->find("android.os.IServiceManager");
    if (!check(service16 && service17, "both versioned models retain service interface")) return;
    check(service16->kind == cg::DeclarationKind::interface &&
          service17->kind == cg::DeclarationKind::interface, "both services remain interfaces");
    check(service16->methods.size() == 16 && service17->methods.size() == 17,
          "real Android source versions retain distinct method counts");
    check(method(*service16, "checkServiceAccess") == nullptr,
          "Android 16 does not gain Android 17 methods");
    const auto* access = method(*service17, "checkServiceAccess");
    if (check(access != nullptr, "Android 17 access method is present")) {
        check(access->aidl_id == 16 && !access->explicit_id, "implicit source ID excludes Binder offset");
        check(access->java_descriptor ==
              "(Landroid/os/IServiceManager$CallerContext;Ljava/lang/String;Ljava/lang/String;)Z",
              "Java method descriptor uses nested-class identity");
        check(access->reply_has_status_header && access->reply_has_return_value &&
              access->reply_uses_return_value_flag, "ordinary return keeps reply framing semantics");
    }
    check(!older->find("android.os.IServiceManager.CallerContext"), "Android 16 lacks newer nested class");
    const auto* caller = newer->find("android.os.IServiceManager.CallerContext");
    if (check(caller != nullptr, "Android 17 owns nested caller declaration")) {
        check(caller->name == "CallerContext" && caller->package == "android.os" &&
              caller->enclosing_names == std::vector<std::string>{"IServiceManager"},
              "package, simple name and enclosing class are distinct");
        check(caller->java_class_descriptor == "Landroid/os/IServiceManager$CallerContext;",
              "nested class uses dollar separator in JVM descriptor");
        check(caller->parent && &newer->declarations[*caller->parent] == service17,
              "nested declaration refers to its actual parent index");
        check(caller->fields.size() == 3, "nested fields are preserved from AIDL source");
    }
    check(service17->binder_descriptor == "android.os.IServiceManager" &&
          service17->java_class_descriptor == "Landroid/os/IServiceManager;",
          "Binder descriptor is separate from Java descriptor");
    const auto* callback = newer->find("android.os.IClientCallback");
    if (check(callback && callback->methods.size() == 1, "imported callback remains available")) {
        check(callback->methods.front().oneway && !callback->methods.front().reply_has_status_header &&
              !callback->methods.front().reply_has_return_value, "real oneway callback has no reply");
    }
    const auto* service = newer->find("android.os.Service");
    if (check(service != nullptr, "imported service union remains available")) {
        check(service->kind == cg::DeclarationKind::union_type, "union is not flattened to record fields");
    }
    check(newer->external_codecs.empty(), "fully declared platform closure has no invented opaque types");
    check(newer->roots.size() == 1 && &newer->declarations[newer->roots.front()] == service17,
          "import closure does not become requested roots");
}

void structured_values() noexcept {
    auto model = load_model("tests/aidl/fixtures/positive", "jl/fixture/IExercise.aidl");
    if (!model) return;
    const auto* exercise = model->find("jl.fixture.IExercise");
    const auto* packet = model->find("jl.fixture.Packet");
    const auto* mode = model->find("jl.fixture.Mode");
    const auto* choice = model->find("jl.fixture.PayloadChoice");
    if (!check(exercise && packet && mode && choice, "all structured inputs survive schema destruction")) return;
    check(packet->fields.size() == 9 && packet->kind == cg::DeclarationKind::record,
          "record preserves all declared fields");
    const std::array descriptors{"I", "J", "Z", "F", "D", "Ljava/lang/String;", "[I", "[B", "I"};
    for (std::size_t index = 0; index < packet->fields.size(); ++index) {
        check(packet->fields[index].ordinal == index, "field source ordinal is preserved");
        check(packet->fields[index].type.java_descriptor == descriptors[index], "field Java lowering is correct");
    }
    check(packet->fields[5].type.nullable && packet->fields[6].type.nullable &&
          packet->fields[6].type.array == cg::ArrayKind::dynamic, "nullable strings and arrays keep their shapes");
    check(packet->fields[8].type.declaration &&
          &model->declarations[*packet->fields[8].type.declaration] == mode,
          "enum use site retains declaration identity despite primitive Java lowering");
    check(mode->kind == cg::DeclarationKind::enumeration && mode->enum_backing_type &&
          mode->enum_backing_type->builtin == cg::BuiltinKind::integer,
          "enum backing type is an explicit normalized type");
    check(choice->kind == cg::DeclarationKind::union_type && choice->fields.size() == 3,
          "union alternatives retain their tagged-union declaration kind");
    check(choice->fields[1].name == "text" && choice->fields[1].type.nullable,
          "nullable union alternative remains a semantic alternative");
    const auto* exchange = method(*exercise, "exchange");
    if (check(exchange && exchange->arguments.size() == 3, "direction method keeps all arguments")) {
        check(exchange->aidl_id == 7 && exchange->explicit_id, "nonconsecutive explicit method ID is preserved");
        check(exchange->arguments[0].direction == cg::Direction::in &&
              exchange->arguments[0].request_encoding == cg::RequestEncoding::value &&
              !exchange->arguments[0].in_reply, "input values occur only in the request");
        check(exchange->arguments[1].direction == cg::Direction::out &&
              exchange->arguments[1].request_encoding == cg::RequestEncoding::none &&
              exchange->arguments[1].in_reply, "output records occur only in the reply");
        check(exchange->arguments[2].direction == cg::Direction::inout &&
              exchange->arguments[2].request_encoding == cg::RequestEncoding::value &&
              exchange->arguments[2].in_reply, "inout values occur in request and reply");
        check(exchange->reply_has_status_header && !exchange->reply_has_return_value,
              "void synchronous calls still read status headers");
        for (std::size_t index = 0; index < exchange->arguments.size(); ++index) {
            check(exchange->arguments[index].ordinal == index && exchange->arguments[index].explicit_direction,
                  "argument order and explicit direction are recorded");
        }
    }
    const auto* compare = method(*exercise, "compare");
    if (check(compare != nullptr, "primitive input method exists")) {
        check(compare->java_descriptor == "(II)I" && !compare->arguments.front().explicit_direction,
              "implicit input direction and primitive method identity survive");
    }
    const auto* describe = method(*exercise, "describe");
    if (check(describe != nullptr, "nullable result method exists")) {
        check(describe->result.nullable && describe->arguments.front().type.nullable,
              "nullable result and parameter metadata remain independent");
        check(annotation(describe->annotations, "nullable") != nullptr,
              "method type annotations remain available to generators");
    }
    const auto* notify = method(*exercise, "notifySamples");
    if (check(notify != nullptr, "oneway method exists")) {
        check(notify->oneway && !notify->reply_has_status_header && !notify->reply_has_return_value &&
              !notify->reply_uses_return_value_flag, "oneway method has no invented reply plan");
    }
}

void nested_types_and_constants() noexcept {
    cg::SourceSet sources{"synthetic", "test-revision", "frontend-revision", {{"fixture", "caller-supplied-id"}}};
    auto model = load_model("tests/aidl/fixtures/normalization", "jl/model/IShapes.aidl", sources);
    if (!model) return;
    check(model->sources.platform == sources.platform && model->sources.revision == sources.revision &&
          model->sources.frontend_revision == sources.frontend_revision &&
          model->sources.inputs.front().content_id == "caller-supplied-id", "caller provenance is preserved without a verification claim");
    const auto* shapes = model->find("jl.model.IShapes");
    const auto* shape = model->find("jl.model.Shape");
    const auto* inner = model->find("jl.model.Shape.Inner");
    const auto* mode = model->find("jl.model.Shape.Mode");
    const auto* token = model->find("jl.model.Outer.Token");
    const auto* box = model->find("jl.model.Box");
    if (!check(shapes && shape && inner && mode && token && box, "nested and generic import closure resolves")) return;
    check(shapes->binder_descriptor == "jl.model.compat.IShapes" &&
          shapes->java_class_descriptor == "Ljl/model/IShapes;", "Descriptor annotation does not rename Java class");
    const auto* descriptor = annotation(shapes->annotations, "Descriptor");
    check(descriptor && descriptor->parameters.size() == 1 &&
          descriptor->parameters.front().first == "value", "evaluated annotation parameters survive");
    const auto* inspect = method(*shapes, "inspect");
    if (check(inspect != nullptr, "nested input method exists")) {
        check(inspect->java_descriptor ==
              "(Ljl/model/Shape$Inner;BLjava/util/List;)Ljl/model/Shape$Inner;",
              "Java method signature combines nested classes, enum byte lowering and erased collection type");
        check(inspect->result.nullable, "nested nullable result is retained");
        check(inspect->arguments[2].type.arguments.size() == 1 &&
              inspect->arguments[2].type.arguments.front().canonical_name == "jl.model.Shape.Inner",
              "erased List descriptor retains semantic type argument");
    }
    check(inner->parent && &model->declarations[*inner->parent] == shape && shape->nested.size() == 2,
          "parent and nested indices refer to the same declarations");
    check(mode->enum_backing_type && mode->enum_backing_type->java_descriptor == "B" &&
          mode->java_class_descriptor == "Ljl/model/Shape$Mode;", "enum class and use-site primitive identities stay separate");
    check(mode->enumerators.size() == 3 && mode->enumerators[0].value == -1 &&
          mode->enumerators[1].value == 7 && mode->enumerators[1].explicit_value,
          "evaluated enum values and explicit-value metadata survive");
    check(mode->enumerators.size() == 3 && mode->enumerators[2].value == 1,
          "boolean-valued enum expression converts through its integral backing type");
    check(token->name == "Token" && token->package == "jl.model" &&
          token->enclosing_names == std::vector<std::string>{"Outer"} && !token->parent,
          "declaration-only nested Java identity does not invent enclosing declaration");
    check(token->java_class_descriptor == "Ljl/model/Outer$Token;" && token->kind == cg::DeclarationKind::opaque,
          "opaque nested type retains real Java descriptor");
    check(box->type_parameters == std::vector<std::string>{"T"} && box->kind == cg::DeclarationKind::opaque,
          "generic opaque declaration keeps formal parameter names");
    const auto* boxed = method(*shapes, "boxed");
    if (check(boxed != nullptr, "generic opaque use is present")) {
        check(boxed->java_descriptor == "(Ljl/model/Box;)V" &&
              boxed->arguments.front().type.arguments.size() == 1,
              "generic use keeps semantic arguments with erased JVM descriptor");
    }
    const auto* boxed_scalars = method(*shapes, "boxedScalars");
    if (check(boxed_scalars && boxed_scalars->arguments.size() == 2, "primitive generic arguments normalize")) {
        check(boxed_scalars->arguments[0].type.arguments.front().java_descriptor == "Ljava/lang/Integer;" &&
              boxed_scalars->arguments[1].type.arguments.front().java_descriptor == "Ljava/lang/Byte;",
              "Java boxes primitive and enum backing types in generic arguments");
        check(boxed_scalars->arguments[0].type.arguments.front().builtin == cg::BuiltinKind::integer &&
              boxed_scalars->arguments[1].type.arguments.front().declaration.has_value(),
              "boxed Java use sites retain the declared AIDL semantic type");
    }
    check(model->external_codecs.size() == 2, "both opaque declarations require external codecs");
    for (const auto& requirement : model->external_codecs) {
        check(model->declarations[requirement.declaration].canonical_name == requirement.canonical_name &&
              model->declarations[requirement.declaration].fields.empty(),
              "external codec requirement identifies an opaque declaration without fabricated fields");
    }
    const auto* generation = field(*shape, "generation");
    if (check(generation && generation->default_value, "constant-referenced default is available")) {
        check(generation->explicit_default && integer(*generation->default_value, 19),
              "AOSP evaluates referenced arithmetic default");
    }
    check(shape->constants.size() == 3 && integer(shape->constants[0].value, 19),
          "named constant stores evaluated numeric value");
    const auto* yes = field(*shape, "yes");
    check(yes && yes->default_value && integer(*yes->default_value, 1) &&
          shape->constants.size() == 3 && integer(shape->constants[2].value, 1),
          "boolean expressions assigned to integral types normalize to integral values");
    check(shape->constants[1].value.expression == "\"value path\"" &&
          std::holds_alternative<std::monostate>(shape->constants[1].value.scalar),
          "string literal remains an upstream literal, not a decoded value");
    const auto* tiny = field(*shape, "tiny");
    if (check(tiny && tiny->default_value, "small floating-point default is retained")) {
        const auto* value = std::get_if<double>(&tiny->default_value->scalar);
        check(value && *value == static_cast<double>(0.0000001f),
              "floating value is not reconstructed from rounded printed expression");
    }
    const auto* matrix = field(*shape, "matrix");
    if (check(matrix && matrix->default_value, "multidimensional array default is available")) {
        check(matrix->type.array == cg::ArrayKind::fixed &&
              matrix->type.fixed_dimensions == std::vector<std::int32_t>{2, 2} &&
              matrix->type.java_descriptor == "[[I", "fixed array dimensions and JVM descriptor agree");
        const auto& rows = matrix->default_value->elements;
        if (check(rows.size() == 2 && rows[0].elements.size() == 2 && rows[1].elements.size() == 2,
                  "multidimensional array constant retains each level")) {
            check(integer(rows[0].elements[0], 1) && integer(rows[0].elements[1], 2) &&
                  integer(rows[1].elements[0], 3) && integer(rows[1].elements[1], 4),
                  "multidimensional array constants retain row order");
        }
    }
    check(shape->source.origin == cg::SourceOrigin::declared &&
          shape->source.file.ends_with("jl/model/Shape.aidl") &&
          shape->source.display.find("Shape.aidl:") != std::string::npos,
          "model owns source file and source-range diagnostic text");
    const auto* fill = method(*shapes, "fill");
    if (check(fill && fill->arguments.size() == 3, "output-array method is present")) {
        check(fill->arguments[0].type.nullable &&
              fill->arguments[0].request_encoding == cg::RequestEncoding::array_length &&
              fill->arguments[0].in_reply, "nullable dynamic out array sends request length and receives contents");
        check(fill->arguments[1].type.array == cg::ArrayKind::fixed &&
              fill->arguments[1].request_encoding == cg::RequestEncoding::none &&
              fill->arguments[1].in_reply, "fixed out array does not send dynamic-array length");
        check(fill->arguments[2].request_encoding == cg::RequestEncoding::value &&
              fill->arguments[2].in_reply, "inout arrays send full request value");
    }
    const auto* names = method(*shapes, "names");
    if (check(names != nullptr, "map and list method is present")) {
        check(names->java_descriptor == "(Ljava/util/Map;)Ljava/util/List;" &&
              names->arguments.front().type.arguments.size() == 2 && names->result.arguments.size() == 1,
              "map and list retain type arguments independently of erased Java identity");
    }
}

void opaque_and_failures() noexcept {
    const auto model = load_model("tests/aidl/fixtures/opaque", "jl/fixture/IOpaqueCarrier.aidl");
    if (model) {
        check(model->external_codecs.size() == 1 &&
              model->external_codecs.front().canonical_name == "jl.fixture.OpaquePayload",
              "opaque source requires a separately resolved semantic codec");
    }
    const auto annotated = load("tests/aidl/fixtures/normalization", "jl/model/AnnotatedBox.aidl");
    if (check(annotated.has_value(), "unsupported model metadata is valid upstream AIDL")) {
        const auto result = cg::normalize(*annotated);
        check(!result && result.error().code == cg::NormalizeErrorCode::unsupported_type() &&
              result.error().declaration == "jl.model.AnnotatedBox" &&
              result.error().source.file.ends_with("jl/model/AnnotatedBox.aidl") &&
              !result.error().message.empty(), "unsupported type parameter annotations return located typed error");
    }
    const auto schema = load("tests/aidl/fixtures/normalization", "jl/model/IOneWay.aidl");
    if (!check(schema.has_value(), "valid load remains usable after normalization rejection")) return;
    const auto first = cg::normalize(*schema);
    const auto second = cg::normalize(*schema);
    if (!check(first && second, "sequential normalization does not consume upstream AST")) return;
    const auto* oneway = first->find("jl.model.IOneWay");
    if (check(oneway && oneway->methods.size() == 1, "interface-level oneway method normalizes")) {
        check(oneway->methods.front().oneway && !oneway->methods.front().reply_has_status_header &&
              !oneway->methods.front().reply_uses_return_value_flag,
              "inherited oneway is effective without a method-level keyword");
    }
    check(first->declarations.front().canonical_name == second->declarations.front().canonical_name &&
          first->declarations.front().methods.front().java_descriptor ==
              second->declarations.front().methods.front().java_descriptor,
          "repeat normalization preserves type and method identities");
}

void deterministic_imports() noexcept {
    const std::array includes{std::string{"tests/aidl/fixtures/positive"}};
    const std::array forward{
        std::string{"tests/aidl/fixtures/positive/jl/fixture/IExercise.aidl"},
        std::string{"tests/aidl/fixtures/positive/jl/fixture/Packet.aidl"}};
    const std::array reverse{forward[1], forward[0]};
    const auto schema1 = aidl::load_schema(forward, includes);
    const auto schema2 = aidl::load_schema(reverse, includes);
    if (!check(schema1 && schema2, "both source-root orders validate")) return;
    auto first = cg::normalize(*schema1);
    auto second = cg::normalize(*schema2);
    if (!check(first && second, "both source-root orders normalize")) return;
    if (!check(first->declarations.size() == second->declarations.size(), "shared imports are deduplicated")) return;
    for (std::size_t index = 0; index < first->declarations.size(); ++index) {
        check(first->declarations[index].canonical_name == second->declarations[index].canonical_name,
              "declaration indices do not depend on root/import order");
        if (index != 0) check(first->declarations[index - 1].canonical_name <
                             first->declarations[index].canonical_name, "declaration order is canonical");
    }
    check(first->roots.size() == 2 && second->roots.size() == 2 &&
          first->roots[0] == second->roots[1] && first->roots[1] == second->roots[0],
          "root order remains caller order independently of stable declaration indices");
    auto moved = std::move(*first);
    check(moved.find("jl.fixture.Packet") != nullptr && moved.find("missing.Type") == nullptr,
          "owning model remains searchable after move");
}

static_assert(!std::default_initializable<cg::NormalizeErrorCode>);
static_assert(!std::constructible_from<cg::NormalizeErrorCode, int>);
static_assert(noexcept(cg::normalize(std::declval<const aidl::Schema&>())));
static_assert(std::is_nothrow_move_constructible_v<cg::Model>);

} // namespace

int main() noexcept {
    android_versions();
    structured_values();
    nested_types_and_constants();
    opaque_and_failures();
    deterministic_imports();
    std::printf("AIDL normalization: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
