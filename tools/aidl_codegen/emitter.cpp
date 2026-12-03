#include "tools/aidl_codegen/emitter.hpp"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/Support/SHA256.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace tools::aidl::codegen {
namespace {

constexpr std::uint32_t no_type = UINT32_MAX;

bool namespace_name(std::string_view name) noexcept {
    // Deliberately admit a conservative ASCII subset. Besides keywords, reject
    // contextual language names and implementation/standard-library reserves;
    // a target must not make successful emission produce an invalid namespace.
    constexpr std::string_view reserved[]{
        "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break",
        "case", "catch", "char", "char8_t", "char16_t", "char32_t", "class", "co_await", "co_return",
        "co_yield", "compl", "concept", "const", "consteval", "constexpr", "constinit", "const_cast",
        "continue", "contract_assert", "decltype", "default", "delete", "do", "double", "dynamic_cast",
        "else", "enum", "explicit", "export", "extern", "false", "final", "float", "for", "friend",
        "goto", "if", "import", "inline", "int", "long", "module", "mutable", "namespace", "new",
        "noexcept", "not", "not_eq", "nullptr", "operator", "or", "or_eq", "override", "private",
        "protected", "public", "register", "reinterpret_cast", "requires", "return", "short", "signed",
        "sizeof", "static", "static_assert", "static_cast", "struct", "switch", "template", "this",
        "thread_local", "throw", "true", "try", "typedef", "typeid", "typename", "union", "unsigned",
        "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
    };
    if (name.empty()) return false;
    while (!name.empty()) {
        const auto end = name.find("::");
        const auto part = name.substr(0, end);
        if (part.empty() || !((part.front() >= 'a' && part.front() <= 'z') ||
            (part.front() >= 'A' && part.front() <= 'Z')) ||
            !std::ranges::all_of(part, [](unsigned char value) noexcept {
                return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
                    (value >= '0' && value <= '9') || value == '_';
            }) || part.find("__") != std::string_view::npos ||
            std::ranges::find(reserved, part) != std::end(reserved) ||
            (part.starts_with("std") && std::ranges::all_of(part.substr(3), [](char value) noexcept {
                return value >= '0' && value <= '9';
            }))) return false;
        if (end == std::string_view::npos) return true;
        name.remove_prefix(end + 2);
    }
    return false;
}

std::string identifier(std::string_view text) noexcept {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string result = "n";
    for (const unsigned char byte : text) {
        if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
            (byte >= '0' && byte <= '9')) {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('_');
            result.push_back(digits[byte >> 4]);
            result.push_back(digits[byte & 15]);
        }
    }
    return result;
}

std::string quoted(std::string_view text) noexcept {
    std::string result = "\"";
    for (const unsigned char byte : text) {
        if (byte == '\\' || byte == '"') {
            result.push_back('\\');
            result.push_back(static_cast<char>(byte));
        } else if (byte >= 32 && byte < 127) {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('\\');
            result.push_back(static_cast<char>('0' + ((byte >> 6) & 7)));
            result.push_back(static_cast<char>('0' + ((byte >> 3) & 7)));
            result.push_back(static_cast<char>('0' + (byte & 7)));
        }
    }
    result.push_back('"');
    return result;
}

std::string type_key(const TypeUse& type) noexcept {
    std::ostringstream out;
    out << quoted(type.canonical_name) << ':' << static_cast<int>(type.builtin)
        << ':' << static_cast<int>(type.array) << ':' << type.nullable << ':'
        << type.heap_nullable << ':' << type.utf8_in_cpp << ':' << quoted(type.java_descriptor);
    for (const auto extent : type.fixed_dimensions) out << ':' << extent;
    for (const auto& argument : type.arguments) out << '<' << type_key(argument) << '>';
    return out.str();
}

// The pinned upstream frontend accepts printable ASCII literals and forbids
// source escapes; it synthesizes only '\0' for a character's default. Do not
// add a second interpretation of unsupported AIDL literal syntax here.
std::optional<std::string> literal_text(std::string_view value) noexcept {
    if (value == "'\\0'") return std::string(1, '\0');
    if (value.size() < 2 || (value.front() != '"' && value.front() != '\'') ||
        value.back() != value.front()) return {};
    value.remove_prefix(1);
    value.remove_suffix(1);
    if (!std::ranges::all_of(value, [](unsigned char c) noexcept {
        return c >= 32 && c < 127 && c != '\\';
    })) return {};
    return std::string{value};
}

struct PlannedField {
    std::string name;
    std::string java_descriptor;
    std::uint32_t type;
    std::uint32_t ordinal;
    std::string role = "value";
    std::uint32_t source_type = no_type;
    std::string default_kind = "implicit";
    std::uint64_t default_bits = 0;
    std::string default_text{};
};

std::string c_member(const PlannedField& field) noexcept {
    // A user may name an out argument "return_value". Its semantic identity
    // remains intact, while the synthetic result occupies a separate C domain.
    return field.role == "return_value" ? "return_value" : "f_" + identifier(field.name);
}

struct PlannedType {
    std::string name;
    std::string java_descriptor;
    std::string c_type;
    std::string kind;
    std::string framing = "none";
    std::uint32_t element = no_type;
    std::uint32_t count = 0;
    bool nullable = false;
    std::vector<PlannedField> fields{};
    std::vector<Enumerator> enumerators{};
    std::string sequence_encoding = "none";
    SemanticRecordProjection::Entry reader{};
    SemanticRecordProjection::Entry writer{};
};

struct PlannedOperation {
    std::string symbol;
    std::string declaration;
    std::string method;
    std::string java_descriptor;
    std::string role;
    std::uint32_t type;
    std::uint32_t source_id = 0;
    bool oneway = false;
    bool status_header = false;
    bool return_value_flag = false;
    std::string binder_descriptor{};
};

class Planner final {
public:
    Planner(const Model& model, const EmitOptions& options, TargetIdentity target) noexcept
        : model_(model), options_(options), target_(target),
          prefix_("codec_v1_" + identifier(options.unit) + "_") {}

    [[nodiscard]] std::expected<GeneratedFiles, EmitError> run() noexcept {
        if (target_.name.empty() || !namespace_name(target_.cpp_namespace) || target_.codec_abi_version != 1) {
            return std::unexpected(EmitError{EmitErrorCode::invalid_model(), {}, {},
                "Generation target needs an identity, a C++ namespace and supported codec ABI version"});
        }
        if (options_.unit.empty() || options_.c_header.empty() ||
            !std::ranges::all_of(options_.c_header, [](unsigned char c) noexcept {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == '/';
            })) {
            return std::unexpected(EmitError{EmitErrorCode::invalid_model(), {}, {},
                "A nonempty unit and portable relative C header name are required"});
        }
        for (const auto& projection : options_.semantic_records) {
            const auto found = std::ranges::find(model_.declarations, projection.canonical_name,
                                                &Declaration::canonical_name);
            if (found == model_.declarations.end() || found->kind != DeclarationKind::opaque ||
                found->java_class_descriptor != projection.java_class_descriptor ||
                projection.fields.empty() || projection.sources.revision.empty() ||
                projection.sources.inputs.empty() || projections_.contains(projection.canonical_name)) {
                return std::unexpected(EmitError{EmitErrorCode::invalid_model(), projection.canonical_name, {},
                    "Semantic projection must uniquely resolve an opaque declaration with exact Java identity, fields and provenance"});
            }
            for (const auto& source : projection.sources.inputs) {
                if (source.path.empty() || source.content_id.size() != 64 ||
                    !std::ranges::all_of(source.content_id, [](unsigned char c) noexcept {
                        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                    })) {
                    return std::unexpected(EmitError{EmitErrorCode::invalid_model(), projection.canonical_name, {},
                        "Semantic projection inputs need exact SHA-256 content identities"});
                }
            }
            projections_.emplace(projection.canonical_name, &projection);
        }
        if (!options_.allow_external_codecs) {
            for (const auto& external : model_.external_codecs) {
                if (!projections_.contains(external.canonical_name)) {
                    return std::unexpected(EmitError{EmitErrorCode::external_schema_required(),
                        external.canonical_name, {}, "A declaration-only Parcelable needs an explicit semantic schema"});
                }
            }
        }
        declaration_types_.resize(model_.declarations.size(), no_type);
        for (std::uint32_t index = 0; index < model_.declarations.size(); ++index) {
            const auto& declaration = model_.declarations[index];
            if (declaration.canonical_name.empty() || declaration_names_.contains(declaration.canonical_name)) {
                return std::unexpected(EmitError{EmitErrorCode::invalid_model(), declaration.canonical_name, {},
                    "Declaration identities must be nonempty and unique"});
            }
            declaration_names_.emplace(declaration.canonical_name, index);
            if (!declaration.type_parameters.empty()) {
                return std::unexpected(EmitError{EmitErrorCode::unsupported_type(), declaration.canonical_name, {},
                    "Generic declaration needs a concrete semantic instantiation"});
            }
            const auto projection = projections_.find(declaration.canonical_name);
            const std::string kind = declaration.kind == DeclarationKind::record || projection != projections_.end() ? "record" :
                declaration.kind == DeclarationKind::union_type ? "union_type" :
                declaration.kind == DeclarationKind::enumeration ? "enumeration" :
                declaration.kind == DeclarationKind::interface ? "binder" : "opaque";
            declaration_types_[index] = add_type(PlannedType{
                .name = declaration.canonical_name,
                .java_descriptor = declaration.java_class_descriptor,
                .c_type = prefix_ + identifier(declaration.canonical_name),
                .kind = kind,
                .framing = projection != projections_.end() ?
                    (projection->second->sized_parcelable ? "sized_parcelable" : "none") :
                    kind == "record" ? "sized_parcelable" : kind == "union_type" ? "union_tag" : "none",
                .reader = projection != projections_.end() ? projection->second->reader : SemanticRecordProjection::Entry{},
                .writer = projection != projections_.end() ? projection->second->writer : SemanticRecordProjection::Entry{},
            });
        }
        for (std::uint32_t index = 0; index < model_.declarations.size(); ++index) {
            const auto result = fill_declaration(index);
            if (!result) return std::unexpected(result.error());
        }
        for (std::uint32_t index = 0; index < model_.declarations.size(); ++index) {
            const auto& declaration = model_.declarations[index];
            const auto type = declaration_types_[index];
            if (types_[type].kind == "record" || types_[type].kind == "union_type") {
                add_operation(declaration.canonical_name, {}, {}, "read_value", type);
                add_operation(declaration.canonical_name, {}, {}, "write_value", type);
            }
            for (const auto& method : declaration.methods) {
                if (!method.user_defined) continue;
                const auto result = add_method(declaration, method);
                if (!result) return std::unexpected(result.error());
            }
        }
        std::vector<std::uint8_t> states(types_.size());
        for (std::uint32_t index = 0; index < types_.size(); ++index) {
            const auto result = order_type(index, states);
            if (!result) return std::unexpected(result.error());
        }
        const auto identity = fingerprint();
        return GeneratedFiles{identity, c_header(identity), cpp_header(), llvm_header(identity)};
    }

private:
    std::uint32_t add_type(PlannedType type) noexcept {
        const auto index = static_cast<std::uint32_t>(types_.size());
        types_.push_back(std::move(type));
        return index;
    }

    [[nodiscard]] std::expected<std::uint32_t, EmitError> type_for(const TypeUse& use,
        std::string_view declaration, std::string_view member) noexcept {
        const auto key = type_key(use);
        if (const auto found = type_indices_.find(key); found != type_indices_.end()) return found->second;
        const auto fail = [&](std::string message) noexcept -> std::expected<std::uint32_t, EmitError> {
            return std::unexpected(EmitError{EmitErrorCode::unsupported_type(), std::string{declaration},
                std::string{member}, std::move(message)});
        };
        PlannedType type{.name = use.canonical_name, .java_descriptor = use.java_descriptor,
            .c_type = prefix_ + "t" + std::to_string(types_.size()), .kind = {}, .nullable = use.nullable};
        if (use.array != ArrayKind::none || use.builtin == BuiltinKind::list) {
            TypeUse element = use;
            if (use.builtin == BuiltinKind::list) {
                if (use.arguments.size() != 1) return fail("Raw List requires a concrete element type");
                element = use.arguments.front();
            } else {
                if (use.array == ArrayKind::fixed && use.fixed_dimensions.size() > 1) {
                    element.fixed_dimensions.erase(element.fixed_dimensions.begin());
                } else {
                    element.array = ArrayKind::none;
                    element.fixed_dimensions.clear();
                }
                element.nullable = false;
                element.heap_nullable = false;
                if (!element.java_descriptor.empty() && element.java_descriptor.front() == '[') {
                    element.java_descriptor.erase(0, 1);
                }
            }
            // Java's writeStringArray/writeStringList permit null elements,
            // independently of the enclosing sequence's @nullable annotation.
            // The C string view can preserve them without changing its layout.
            if (element.array == ArrayKind::none && element.builtin == BuiltinKind::string) {
                element.nullable = true;
            }
            const auto resolved = type_for(element, declaration, member);
            if (!resolved) return resolved;
            type.element = *resolved;
            if (use.array == ArrayKind::fixed) {
                if (use.fixed_dimensions.empty()) return fail("Fixed array has no dimensions");
                const auto extent = use.fixed_dimensions.front();
                if (extent <= 0) return fail("Fixed array extent is invalid");
                if (use.nullable) return fail("Nullable fixed arrays need an explicit optional value schema");
                type.kind = "fixed_array";
                type.count = static_cast<std::uint32_t>(extent);
            } else {
                type.kind = "dynamic_array";
                if (use.builtin == BuiltinKind::list) {
                    const auto& item = types_[*resolved];
                    type.sequence_encoding = item.kind == "string" ? "string_list" :
                        item.kind == "record" || item.kind == "union_type" || item.kind == "opaque" ||
                        (item.kind == "optional" && (types_[item.element].kind == "record" || types_[item.element].kind == "union_type")) ?
                        "typed_list" : "value_list";
                } else type.sequence_encoding = "array";
            }
        } else if (use.builtin == BuiltinKind::defined) {
            if (!use.declaration || *use.declaration >= declaration_types_.size()) {
                return std::unexpected(EmitError{EmitErrorCode::invalid_model(), std::string{declaration},
                    std::string{member}, "Defined type has an invalid declaration index"});
            }
            const auto base = declaration_types_[*use.declaration];
            if (model_.declarations[*use.declaration].canonical_name != use.canonical_name) {
                return std::unexpected(EmitError{EmitErrorCode::invalid_model(), std::string{declaration},
                    std::string{member}, "Defined type index and identity disagree"});
            }
            if (!use.arguments.empty()) return fail("Generic use requires a concrete semantic instantiation");
            if (use.nullable && types_[base].kind != "binder" && types_[base].kind != "opaque") {
                type.kind = "optional";
                type.element = base;
            } else if (use.nullable) {
                type.kind = types_[base].kind;
                type.c_type = types_[base].c_type;
            } else {
                type_indices_.emplace(key, base);
                return base;
            }
        } else {
            switch (use.builtin) {
            case BuiltinKind::void_type: type.kind = "void_type"; type.c_type = "void"; break;
            case BuiltinKind::boolean: type.kind = "boolean"; type.c_type = "uint8_t"; break;
            case BuiltinKind::byte: type.kind = "byte"; type.c_type = "int8_t"; break;
            case BuiltinKind::character: type.kind = "character"; type.c_type = "uint16_t"; break;
            case BuiltinKind::integer: type.kind = "integer"; type.c_type = "int32_t"; break;
            case BuiltinKind::long_integer: type.kind = "long_integer"; type.c_type = "int64_t"; break;
            case BuiltinKind::floating: type.kind = "floating"; type.c_type = "float"; break;
            case BuiltinKind::double_precision: type.kind = "double_precision"; type.c_type = "double"; break;
            case BuiltinKind::string: type.kind = "string"; type.c_type = "codec_string"; break;
            case BuiltinKind::binder: type.kind = "binder"; break;
            case BuiltinKind::file_descriptor: type.kind = "file_descriptor"; type.c_type = "int32_t"; break;
            case BuiltinKind::parcel_file_descriptor: type.kind = "parcel_file_descriptor"; type.c_type = "int32_t"; break;
            default: return fail("Type has no supported C ABI mapping: " + use.canonical_name);
            }
            if (use.nullable && type.kind != "string" && type.kind != "binder" && type.kind != "parcel_file_descriptor") {
                return fail("Nullable scalar has no supported Java/Parcel lowering");
            }
        }
        if (type.kind == "dynamic_array" || type.kind == "fixed_array" || type.kind == "optional") {
            // Resolve children before assigning the emitted type name: resolving
            // an element may have appended several other types.
            type.c_type = prefix_ + "t" + std::to_string(types_.size());
        }
        const auto index = add_type(std::move(type));
        type_indices_.emplace(key, index);
        return index;
    }

    [[nodiscard]] std::expected<void, EmitError> fill_declaration(std::uint32_t index) noexcept {
        const auto& declaration = model_.declarations[index];
        const auto target = declaration_types_[index];
        const auto projection = projections_.find(declaration.canonical_name);
        if (declaration.kind == DeclarationKind::opaque && !options_.allow_external_codecs && projection == projections_.end()) {
            return std::unexpected(EmitError{EmitErrorCode::external_schema_required(), declaration.canonical_name,
                {}, "A declaration-only Parcelable needs an explicit semantic schema"});
        }
        if (declaration.kind == DeclarationKind::enumeration) {
            if (!declaration.enum_backing_type) {
                return std::unexpected(EmitError{EmitErrorCode::invalid_model(), declaration.canonical_name,
                    {}, "Enum has no resolved backing type"});
            }
            const auto backing = type_for(*declaration.enum_backing_type, declaration.canonical_name, {});
            if (!backing) return std::unexpected(backing.error());
            types_[target].element = *backing;
            types_[target].enumerators = declaration.enumerators;
        }
        if (declaration.kind != DeclarationKind::record && declaration.kind != DeclarationKind::union_type &&
            projection == projections_.end()) return {};
        std::map<std::string, bool> fields;
        const auto& source_fields = projection == projections_.end() ? declaration.fields : projection->second->fields;
        for (const auto& field : source_fields) {
            if (field.name.empty() || fields.contains(field.name)) {
                return std::unexpected(EmitError{EmitErrorCode::invalid_model(), declaration.canonical_name,
                    field.name, "Field identities must be nonempty and unique"});
            }
            fields.emplace(field.name, true);
            const auto resolved = type_for(field.type, declaration.canonical_name, field.name);
            if (!resolved) return std::unexpected(resolved.error());
            if (types_[*resolved].kind == "void_type") {
                return std::unexpected(EmitError{EmitErrorCode::invalid_model(), declaration.canonical_name,
                    field.name, "Record field cannot have void type"});
            }
            types_[target].fields.push_back({field.name, field.type.java_descriptor,
                *resolved, static_cast<std::uint32_t>(field.ordinal)});
            auto& member = types_[target].fields.back();
            if (field.default_value) {
                const auto& value = *field.default_value;
                member.default_kind = "unsupported";
                member.default_text = value.expression;
                if (const auto* boolean = std::get_if<bool>(&value.scalar)) {
                    member.default_kind = "integer";
                    member.default_bits = *boolean ? 1 : 0;
                } else if (const auto* integer = std::get_if<std::int64_t>(&value.scalar)) {
                    member.default_kind = "integer";
                    member.default_bits = static_cast<std::uint64_t>(*integer);
                } else if (const auto* floating = std::get_if<double>(&value.scalar)) {
                    member.default_kind = "floating";
                    member.default_bits = types_[*resolved].kind == "floating" ?
                        std::bit_cast<std::uint32_t>(static_cast<float>(*floating)) : std::bit_cast<std::uint64_t>(*floating);
                } else if (value.expression == "null") {
                    member.default_kind = "null_value";
                } else if (types_[*resolved].kind == "string") {
                    if (const auto text = literal_text(value.expression)) {
                        member.default_kind = "string";
                        member.default_text = *text;
                    }
                } else if (types_[*resolved].kind == "character") {
                    if (const auto text = literal_text(value.expression); text && text->size() == 1 &&
                        static_cast<unsigned char>(text->front()) < 128) {
                        member.default_kind = "integer";
                        member.default_bits = static_cast<unsigned char>(text->front());
                    }
                }
            }
        }
        if (declaration.kind == DeclarationKind::union_type && types_[target].fields.empty()) {
            return std::unexpected(EmitError{EmitErrorCode::invalid_model(), declaration.canonical_name,
                {}, "Union requires at least one alternative"});
        }
        return {};
    }

    void add_operation(std::string_view declaration, std::string_view method,
                       std::string_view java_descriptor, std::string role,
                       std::uint32_t type, const Method* source = nullptr) noexcept {
        const auto symbol = prefix_ + identifier(declaration) + "_" +
            (method.empty() ? "" : identifier(method) + "_") + role;
        operations_.push_back({symbol, std::string{declaration}, std::string{method},
            std::string{java_descriptor}, std::move(role), type,
            source ? source->aidl_id : 0, source && source->oneway,
            source && source->reply_has_status_header,
            source && source->reply_uses_return_value_flag});
        auto& operation = operations_.back();
        if (source) {
            const auto* owner = model_.find(declaration);
            if (owner && owner->binder_descriptor) operation.binder_descriptor = *owner->binder_descriptor;
        }
        if (operation.role != "read_reply" && operation.role != "write_reply") {
            operation.status_header = false;
            operation.return_value_flag = false;
        }
    }

    [[nodiscard]] std::expected<void, EmitError> add_method(
        const Declaration& declaration, const Method& method) noexcept {
        const auto request_index = add_type(PlannedType{
            .name = declaration.canonical_name + "." + method.name + "$request",
            .java_descriptor = method.java_descriptor,
            .c_type = prefix_ + identifier(declaration.canonical_name) + "_" + identifier(method.name) + "_request",
            .kind = "record",
        });
        std::optional<std::uint32_t> reply_index;
        if (!method.oneway) {
            reply_index = add_type(PlannedType{
                .name = declaration.canonical_name + "." + method.name + "$reply",
                .java_descriptor = method.java_descriptor,
                .c_type = prefix_ + identifier(declaration.canonical_name) + "_" + identifier(method.name) + "_reply",
                .kind = "record",
            });
            if (method.result.builtin != BuiltinKind::void_type) {
                const auto result = type_for(method.result, declaration.canonical_name, method.name);
                if (!result) return std::unexpected(result.error());
                types_[*reply_index].fields.push_back({"return_value", method.result.java_descriptor, *result, 0, "return_value", *result});
            }
        } else if (method.result.builtin != BuiltinKind::void_type) {
            return std::unexpected(EmitError{EmitErrorCode::invalid_model(), declaration.canonical_name,
                method.name, "Oneway method cannot have a result"});
        }
        for (const auto& argument : method.arguments) {
            const auto resolved = type_for(argument.type, declaration.canonical_name, method.name + "." + argument.name);
            if (!resolved) return std::unexpected(resolved.error());
            if (argument.request_encoding == RequestEncoding::value) {
                types_[request_index].fields.push_back({argument.name, argument.type.java_descriptor,
                    *resolved, static_cast<std::uint32_t>(argument.ordinal)});
            } else if (argument.request_encoding == RequestEncoding::array_length) {
                TypeUse length;
                length.canonical_name = "int";
                length.java_descriptor = "I";
                length.builtin = BuiltinKind::integer;
                const auto length_type = type_for(length, declaration.canonical_name, argument.name);
                if (!length_type) return std::unexpected(length_type.error());
                types_[request_index].fields.push_back({argument.name + "$requested_length", "I",
                    *length_type, static_cast<std::uint32_t>(argument.ordinal), "output_array_length", *resolved});
            }
            if (argument.in_reply) {
                if (!reply_index) return std::unexpected(EmitError{EmitErrorCode::invalid_model(),
                    declaration.canonical_name, method.name, "Oneway method cannot have output arguments"});
                types_[*reply_index].fields.push_back({argument.name, argument.type.java_descriptor,
                    *resolved, static_cast<std::uint32_t>(argument.ordinal)});
            }
        }
        add_operation(declaration.canonical_name, method.name, method.java_descriptor, "read_request", request_index, &method);
        add_operation(declaration.canonical_name, method.name, method.java_descriptor, "write_request", request_index, &method);
        if (reply_index) {
            add_operation(declaration.canonical_name, method.name, method.java_descriptor, "read_reply", *reply_index, &method);
            add_operation(declaration.canonical_name, method.name, method.java_descriptor, "write_reply", *reply_index, &method);
        }
        return {};
    }

    [[nodiscard]] std::expected<void, EmitError> order_type(
        std::uint32_t index, std::vector<std::uint8_t>& states) noexcept {
        if (states[index] == 2) return {};
        if (states[index] == 1) return std::unexpected(EmitError{EmitErrorCode::recursive_value(),
            types_[index].name, {}, "Recursive by-value record has no finite C ABI layout"});
        states[index] = 1;
        const auto& type = types_[index];
        if (type.kind == "enumeration" || type.kind == "fixed_array" ||
            (type.kind == "optional" && types_[type.element].kind == "enumeration")) {
            const auto result = order_type(type.element, states);
            if (!result) return result;
        }
        for (const auto& field : type.fields) {
            const auto result = order_type(field.type, states);
            if (!result) return result;
        }
        states[index] = 2;
        order_.push_back(index);
        return {};
    }

    std::string fingerprint() const noexcept {
        std::ostringstream identity;
        identity << "codec-abi-v1\n" << quoted(target_.name) << '\n'
                 << quoted(target_.cpp_namespace) << ':' << target_.codec_abi_version << '\n'
                 << quoted(options_.unit) << '\n'
                 << quoted(model_.sources.platform) << '\n' << quoted(model_.sources.revision)
                 << '\n' << quoted(model_.sources.frontend_revision) << '\n';
        auto inputs = model_.sources.inputs;
        std::ranges::sort(inputs, {}, &SourceInput::path);
        for (const auto& input : inputs) identity << quoted(input.path) << ':' << quoted(input.content_id) << '\n';
        for (const auto& [name, projection] : projections_) {
            identity << "projection:" << quoted(name) << ':' << quoted(projection->java_class_descriptor)
                     << ':' << quoted(projection->sources.platform) << ':' << quoted(projection->sources.revision)
                     << ':' << projection->sized_parcelable << '\n'
                     << quoted(projection->reader.name) << ':' << quoted(projection->reader.descriptor) << '\n'
                     << quoted(projection->writer.name) << ':' << quoted(projection->writer.descriptor) << '\n';
            auto projection_inputs = projection->sources.inputs;
            std::ranges::sort(projection_inputs, {}, &SourceInput::path);
            for (const auto& input : projection_inputs) identity << quoted(input.path) << ':' << quoted(input.content_id) << '\n';
            for (const auto& field : projection->fields) identity << quoted(field.name) << ':' << type_key(field.type)
                << ':' << field.ordinal << ':' << (field.default_value ? quoted(field.default_value->expression) : "") << '\n';
        }
        for (const auto& type : types_) {
            identity << quoted(type.name) << ':' << quoted(type.java_descriptor) << ':' << type.kind
                     << ':' << type.element << ':' << type.count << ':' << type.nullable << ':' << type.framing
                     << ':' << type.sequence_encoding << '\n';
            for (const auto& field : type.fields) identity << quoted(field.name) << ':'
                << quoted(field.java_descriptor) << ':' << field.type << ':' << field.ordinal << ':'
                << field.role << ':' << field.source_type << ':' << field.default_kind << ':'
                << field.default_bits << ':' << quoted(field.default_text) << '\n';
            for (const auto& value : type.enumerators) identity << quoted(value.name) << ':' << value.value << '\n';
        }
        for (const auto& operation : operations_) identity << quoted(operation.symbol) << ':'
            << quoted(operation.declaration) << ':' << quoted(operation.method) << ':'
            << quoted(operation.java_descriptor) << ':' << operation.role << ':' << operation.type
            << ':' << operation.source_id << ':' << operation.oneway << ':' << operation.status_header
            << ':' << operation.return_value_flag << ':' << quoted(operation.binder_descriptor) << '\n';
        // Default values and annotations can affect wire behavior even when
        // their C record layouts agree. Preserve their source semantics too.
        const auto write_annotations = [&](const std::vector<Annotation>& annotations) noexcept {
            for (const auto& annotation : annotations) {
                identity << quoted(annotation.name);
                for (const auto& [key, value] : annotation.parameters) identity << quoted(key) << quoted(value);
                identity << '\n';
            }
        };
        for (const auto& declaration : model_.declarations) {
            write_annotations(declaration.annotations);
            for (const auto& field : declaration.fields) {
                identity << quoted(field.name) << ':' << field.explicit_default << ':';
                if (field.default_value) identity << quoted(field.default_value->expression);
                identity << '\n';
                write_annotations(field.annotations);
            }
            for (const auto& method : declaration.methods) {
                write_annotations(method.annotations);
                for (const auto& argument : method.arguments) {
                    identity << static_cast<int>(argument.direction) << ':' << static_cast<int>(argument.request_encoding)
                             << ':' << argument.in_reply << ':' << type_key(argument.type) << '\n';
                    write_annotations(argument.annotations);
                }
            }
        }
        const auto bytes = identity.str();
        const auto digest = llvm::SHA256::hash(llvm::ArrayRef{
            reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
        constexpr std::string_view hex = "0123456789abcdef";
        std::string result;
        result.reserve(digest.size() * 2);
        for (const auto byte : digest) { result.push_back(hex[byte >> 4]); result.push_back(hex[byte & 15]); }
        return result;
    }

    bool compound(const PlannedType& type) const noexcept {
        return type.kind == "record" || type.kind == "union_type" ||
            type.kind == "dynamic_array" || type.kind == "fixed_array";
    }

    std::string c_header(std::string_view identity) const noexcept {
        std::ostringstream out;
        out << "/* Generated from one resolved AIDL model. Do not edit. */\n#pragma once\n\n"
            << "#include <sdk/os/codec_abi.h>\n\n"
            << "#define " << prefix_ << "schema_id " << quoted(identity) << "\n"
            << "#define " << prefix_ << "abi_version UINT32_C(1)\n\n";
        for (const auto& type : types_) {
            if (compound(type)) out << "typedef struct " << type.c_type << ' ' << type.c_type << ";\n";
            else if (type.kind == "opaque") out << "typedef struct " << type.c_type << "_opaque* " << type.c_type << ";\n";
            else if (type.kind == "binder") out << "typedef codec_binder* " << type.c_type << ";\n";
        }
        out << '\n';
        for (const auto index : order_) {
            const auto& type = types_[index];
            if (type.kind == "optional") {
                out << "typedef const " << types_[type.element].c_type << "* " << type.c_type << ";\n";
            } else if (type.kind == "enumeration") {
                out << "typedef " << types_[type.element].c_type << ' ' << type.c_type << ";\n";
                for (const auto& value : type.enumerators) {
                    out << "#define " << type.c_type << '_' << identifier(value.name) << " ((" << type.c_type << ")(";
                    if (value.value == std::numeric_limits<std::int64_t>::min()) out << "-INT64_C(9223372036854775807)-1";
                    else out << "INT64_C(" << value.value << ')';
                    out << "))\n";
                }
            } else if (compound(type)) {
                out << "struct " << type.c_type << " {\n";
                if (type.kind == "dynamic_array") {
                    out << "    const " << types_[type.element].c_type << "* data;\n    int32_t size;\n";
                } else if (type.kind == "fixed_array") {
                    out << "    " << types_[type.element].c_type << " data[" << type.count << "];\n";
                } else {
                    if (type.kind == "union_type") out << "    int32_t tag;\n    union {\n";
                    if (type.fields.empty()) out << "    uint8_t reserved;\n";
                    for (const auto& field : type.fields) out << "    " << (type.kind == "union_type" ? "    " : "")
                        << types_[field.type].c_type << ' ' << c_member(field) << ";\n";
                    if (type.kind == "union_type") out << "    } value;\n";
                }
                out << "};\n";
            }
        }
        out << "\n#ifdef __cplusplus\n#define CODEC_GENERATED_NOEXCEPT noexcept\nextern \"C\" {\n"
            << "#else\n#define CODEC_GENERATED_NOEXCEPT\n#endif\n\n";
        for (const auto& operation : operations_) {
            out << "codec_status " << operation.symbol << "(codec_call*, "
                << (operation.role.starts_with("write") ? "const " : "") << types_[operation.type].c_type
                << "*) CODEC_GENERATED_NOEXCEPT;\n";
        }
        out << "\n#ifdef __cplusplus\n}\n#endif\n#undef CODEC_GENERATED_NOEXCEPT\n";
        return out.str();
    }

    std::string cpp_header() const noexcept {
        std::ostringstream out;
        out << "// Generated typed calls. Decoded views borrow the supplied call;\n"
            << "// they expire on explicit reset, failure, or context release. Wrappers\n"
            << "// never reset implicitly, so earlier decoded values can be serialized.\n#pragma once\n\n"
            << "#include " << quoted(options_.c_header) << "\n#include <backend/contracts/os/codec.hpp>\n"
            << "#include <array>\n#include <expected>\n#include <string_view>\n#include <utility>\n\nnamespace "
            << target_.cpp_namespace << "::" << identifier(options_.unit) << " {\n\n"
            << "inline constexpr std::string_view schema_id{" << prefix_ << "schema_id};\n"
            << "inline constexpr std::array<std::string_view, " << operations_.size() << "> operation_symbols{{\n";
        for (const auto& operation : operations_) out << "    " << quoted(operation.symbol) << ",\n";
        out << "}};\n\n";
        for (const auto& operation : operations_) {
            const bool write = operation.role.starts_with("write");
            const auto& type = types_[operation.type];
            const auto name = identifier(operation.declaration) + "_" +
                (operation.method.empty() ? "" : identifier(operation.method) + "_") + operation.role;
            const auto semantic = operation.declaration + (operation.method.empty() ? "" : "." + operation.method) + ":" + operation.role;
            out << "template<backend::contracts::os::Codec::Invocation<decltype(&" << operation.symbol
                << "), " << (write ? "const " : "") << type.c_type << "> Call>\n"
                << "[[nodiscard, clang::always_inline]] inline auto " << name
                << "(decltype(&" << operation.symbol << ") entry, Call call";
            if (write) out << ", const " << type.c_type << "& value";
            out << ") noexcept -> std::expected<" << (write ? "void" : type.c_type)
                << ", typename decltype(call.result(std::string_view{}))::error_type> {\n";
            if (!write) out << "    " << type.c_type << " value{};\n";
            out << "    auto result = call.invoke(entry, value, " << quoted(semantic) << ");\n";
            if (write) out << "    return result;\n";
            else out << "    if (!result) return std::unexpected(std::move(result.error()));\n    return value;\n";
            out << "}\n\n";
        }
        out << "} // namespace " << target_.cpp_namespace << "::" << identifier(options_.unit) << '\n';
        return out.str();
    }

    std::string llvm_header(std::string_view identity) const noexcept {
        std::ostringstream out;
        out << "// Generated semantic bindings and target C layout evidence. Do not edit.\n#pragma once\n\n"
            << "#include " << quoted(options_.c_header) << "\n"
            << "#include \"backend/common/os/bootstrap/codec_schema.hpp\"\n"
            << "#include <array>\n#include <cstddef>\n\n"
            << "namespace " << target_.cpp_namespace << "::" << identifier(options_.unit) << " {\n\n";
        for (std::uint32_t index = 0; index < types_.size(); ++index) {
            const auto& type = types_[index];
            if (type.fields.empty()) continue;
            out << "inline constexpr std::array<::backend::common::os::detail::CodecFieldBinding, " << type.fields.size() << "> fields_" << index << "{{\n";
            for (std::uint32_t member = 0; member < type.fields.size(); ++member) {
                const auto& field = type.fields[member];
                out << "    {" << quoted(field.name) << ", " << quoted(field.java_descriptor) << ", " << field.type
                    << ", " << (type.kind == "union_type" ? 1 : member) << ", " << field.ordinal << ", offsetof("
                    << type.c_type << ", " << (type.kind == "union_type" ? "value." : "") << c_member(field)
                    << "), ::backend::common::os::detail::CodecFieldRole::" << field.role << ", " << field.source_type
                    << "U, ::backend::common::os::detail::CodecDefaultKind::" << field.default_kind << ", UINT64_C(" << field.default_bits
                    << "), std::string_view{" << quoted(field.default_text) << ", " << field.default_text.size() << "}},\n";
            }
            out << "}};\n";
        }
        out << "\ninline constexpr std::array<::backend::common::os::detail::CodecTypeBinding, " << types_.size() << "> types{{\n";
        for (std::uint32_t index = 0; index < types_.size(); ++index) {
            const auto& type = types_[index];
            out << "    {" << quoted(type.name) << ", " << quoted(type.java_descriptor)
                << ", ::backend::common::os::detail::CodecTypeKind::" << type.kind << ", " << type.element << "U, " << type.count << "U, "
                << (type.nullable ? "true" : "false") << ", ::backend::common::os::detail::CodecRecordFraming::" << type.framing << ", "
                << (type.fields.empty() ? "{}" : "fields_" + std::to_string(index)) << ", ";
            if (type.kind == "void_type") out << "0, 1";
            else out << "sizeof(" << type.c_type << "), alignof(" << type.c_type << ')';
            out << ", ::backend::common::os::detail::CodecSequenceEncoding::" << type.sequence_encoding
                << ", {" << quoted(type.reader.name) << ", " << quoted(type.reader.descriptor) << "}, {"
                << quoted(type.writer.name) << ", " << quoted(type.writer.descriptor) << "}},\n";
        }
        out << "}};\n\ninline constexpr std::array<::backend::common::os::detail::CodecOperationBinding, " << operations_.size() << "> operations{{\n";
        for (const auto& operation : operations_) {
            out << "    {" << quoted(operation.symbol) << ", " << quoted(operation.declaration) << ", " << quoted(operation.method)
                << ", " << quoted(operation.java_descriptor) << ", ::backend::common::os::detail::CodecOperationRole::" << operation.role
                << ", " << operation.type << "U, " << operation.source_id << "U, " << (operation.oneway ? "true" : "false")
                << ", " << (operation.status_header ? "true" : "false") << ", " << (operation.return_value_flag ? "true" : "false")
                << ", " << quoted(operation.binder_descriptor) << "},\n";
        }
        out << "}};\n\ninline constexpr ::backend::common::os::detail::CodecSchemaBinding schema{::backend::common::os::detail::codec_abi_version, " << quoted(identity) << ", "
            << quoted(model_.sources.platform) << ", " << quoted(model_.sources.revision) << ", types, operations};\n\n"
            << "[[nodiscard]] inline std::expected<::backend::common::os::detail::CodecLlvmBindings, ::backend::common::os::detail::CodecLayoutError>\n"
            << "build_bindings(llvm::LLVMContext& context, const llvm::DataLayout& layout) noexcept {\n"
            << "    return ::backend::common::os::detail::build_codec_llvm_bindings(schema, context, layout);\n}\n\n"
            << "} // namespace " << target_.cpp_namespace << "::" << identifier(options_.unit) << '\n';
        return out.str();
    }

    const Model& model_;
    const EmitOptions& options_;
    TargetIdentity target_;
    std::string prefix_;
    std::vector<PlannedType> types_;
    std::vector<PlannedOperation> operations_;
    std::vector<std::uint32_t> declaration_types_;
    std::vector<std::uint32_t> order_;
    std::map<std::string, std::uint32_t> declaration_names_;
    std::map<std::string, std::uint32_t> type_indices_;
    std::map<std::string, const SemanticRecordProjection*> projections_;
};

} // namespace

std::expected<GeneratedFiles, EmitError> detail::emit(
    const Model& model, const EmitOptions& options, TargetIdentity target) noexcept {
    return Planner{model, options, target}.run();
}

} // namespace tools::aidl::codegen
