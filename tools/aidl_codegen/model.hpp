#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace jl::tools::aidl::codegen {

// These categories describe compiler data, not exported SDK error codes.
enum class DeclarationKind { record, enumeration, union_type, interface, opaque };
enum class BuiltinKind {
    defined, void_type, boolean, byte, character, integer, long_integer,
    floating, double_precision, string, binder, file_descriptor,
    parcel_file_descriptor, parcelable_holder, char_sequence, list, map,
};
enum class ArrayKind { none, dynamic, fixed };
enum class Direction { in, out, inout };
enum class RequestEncoding { none, value, array_length };
enum class SourceOrigin { declared, derived, internal };

struct SourceLocation {
    std::string file;
    std::string display;
    SourceOrigin origin = SourceOrigin::declared;
};

struct Annotation {
    std::string name;
    // Evaluated by the upstream AST, never reparsed as declarations by us.
    std::vector<std::pair<std::string, std::string>> parameters;
};

struct TypeUse {
    std::string canonical_name;
    BuiltinKind builtin = BuiltinKind::defined;
    // Index into Model::declarations; absent for built-in types.
    std::optional<std::size_t> declaration;
    ArrayKind array = ArrayKind::none;
    std::vector<std::int32_t> fixed_dimensions;
    std::vector<TypeUse> arguments;
    bool nullable = false;
    bool heap_nullable = false;
    bool utf8_in_cpp = false;
    // Java use-site descriptor: an enum uses its primitive backing type, while
    // primitive/enum generic arguments use their boxed Java class descriptor.
    std::string java_descriptor;
    std::vector<Annotation> annotations;
};

struct Constant {
    // Upstream's canonical, evaluated literal/expression. String and character
    // literals retain AIDL escaping; this is not a decoded UTF-8 string value.
    std::string expression;
    std::variant<std::monostate, bool, std::int64_t, double> scalar;
    std::vector<Constant> elements;
};

struct Field {
    std::string name;
    TypeUse type;
    std::size_t ordinal = 0;
    bool explicit_default = false;
    std::optional<Constant> default_value;
    SourceLocation source;
    std::vector<Annotation> annotations;
};

struct Enumerator {
    std::string name;
    std::int64_t value = 0;
    bool explicit_value = false;
    SourceLocation source;
};

struct NamedConstant {
    std::string name;
    TypeUse type;
    Constant value;
    SourceLocation source;
};

struct Argument {
    std::string name;
    TypeUse type;
    Direction direction = Direction::in;
    bool explicit_direction = false;
    std::size_t ordinal = 0;
    RequestEncoding request_encoding = RequestEncoding::none;
    bool in_reply = false;
    SourceLocation source;
    std::vector<Annotation> annotations;
};

struct Method {
    std::string name;
    std::uint32_t aidl_id = 0; // Excludes FIRST_CALL_TRANSACTION.
    bool explicit_id = false;
    bool oneway = false; // Includes an inherited interface-level oneway.
    bool user_defined = true;
    TypeUse result;
    std::vector<Argument> arguments;
    std::string java_descriptor;
    bool reply_has_status_header = true;
    bool reply_has_return_value = false;
    // Parcelable results and out/inout values use RETURN_VALUE semantics.
    bool reply_uses_return_value_flag = true;
    SourceLocation source;
    std::vector<Annotation> annotations;
};

struct Declaration {
    std::string canonical_name;
    // Simple class name. Nesting is separate from the package, including
    // declaration-only names such as WindowManager.LayoutParams.
    std::string name;
    std::string package;
    std::vector<std::string> enclosing_names;
    DeclarationKind kind = DeclarationKind::opaque;
    // Identity of the Java class itself, distinct from TypeUse's lowering.
    std::string java_class_descriptor;
    // Only interfaces have a Binder descriptor; @Descriptor may override it.
    std::optional<std::string> binder_descriptor;
    std::optional<std::size_t> parent;
    std::vector<std::size_t> nested;
    std::vector<std::string> type_parameters;
    std::vector<Field> fields;
    std::vector<Method> methods;
    std::vector<NamedConstant> constants;
    std::optional<TypeUse> enum_backing_type;
    std::vector<Enumerator> enumerators;
    SourceLocation source;
    std::vector<Annotation> annotations;
};

struct ExternalCodecRequirement {
    std::size_t declaration = 0;
    std::string canonical_name;
    std::string java_class_descriptor;
    SourceLocation source;
};

struct SourceInput {
    std::string path;
    std::string content_id;
};

// Provenance supplied by the build action. Normalization performs no fetching
// and does not claim to verify caller-supplied content identities.
struct SourceSet {
    std::string platform;
    std::string revision;
    std::string frontend_revision;
    std::vector<SourceInput> inputs;
};

struct Model {
    SourceSet sources;
    // Canonical-name order gives deterministic indices across import order.
    std::vector<Declaration> declarations;
    // Top-level declarations of requested source files, in request order.
    std::vector<std::size_t> roots;
    std::vector<ExternalCodecRequirement> external_codecs;

    [[nodiscard]] const Declaration* find(std::string_view name) const noexcept {
        for (const auto& declaration : declarations) {
            if (declaration.canonical_name == name) return &declaration;
        }
        return nullptr;
    }
};

class [[clang::trivial_abi]] NormalizeErrorCode final {
public:
    [[nodiscard]] static constexpr NormalizeErrorCode invalid_ast() noexcept { return NormalizeErrorCode{Kind::invalid_ast}; }
    [[nodiscard]] static constexpr NormalizeErrorCode unresolved_type() noexcept { return NormalizeErrorCode{Kind::unresolved_type}; }
    [[nodiscard]] static constexpr NormalizeErrorCode unsupported_type() noexcept { return NormalizeErrorCode{Kind::unsupported_type}; }
    [[nodiscard]] static constexpr NormalizeErrorCode invalid_constant() noexcept { return NormalizeErrorCode{Kind::invalid_constant}; }
    friend constexpr bool operator==(NormalizeErrorCode, NormalizeErrorCode) noexcept = default;

private:
    enum class Kind { invalid_ast, unresolved_type, unsupported_type, invalid_constant };
    explicit constexpr NormalizeErrorCode(Kind value) noexcept : value_(value) {}
    Kind value_;
};

struct NormalizeError {
    NormalizeErrorCode code;
    std::string declaration;
    std::string member;
    SourceLocation source;
    std::string message;
};

} // namespace jl::tools::aidl::codegen
