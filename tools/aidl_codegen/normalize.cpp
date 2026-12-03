#include "tools/aidl_codegen/normalize.hpp"

#include "tools/aidl_frontend/frontend.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <sstream>
#include <utility>

namespace jl::tools::aidl::codegen {
namespace {

SourceLocation location(const AidlNode& node) noexcept {
    const auto& source = node.GetLocation();
    std::ostringstream display;
    display << source;
    return {source.GetFile(), std::move(display).str(),
            source.IsInternal() ? SourceOrigin::internal :
            source.IsDerived() ? SourceOrigin::derived : SourceOrigin::declared};
}

std::vector<Annotation> annotations(const AidlAnnotatable& node) noexcept {
    std::vector<Annotation> result;
    for (const auto& annotation : node.GetAnnotations()) {
        Annotation value{annotation->GetName(), {}};
        for (const auto& [name, parameter] : annotation->AnnotationParams(AidlConstantValueDecorator)) {
            value.parameters.emplace_back(name, parameter);
        }
        result.push_back(std::move(value));
    }
    return result;
}

std::vector<Annotation> member_annotations(const AidlAnnotatable& member,
                                           const AidlTypeSpecifier& type) noexcept {
    auto result = annotations(member);
    // AOSP stores source method/field annotations on their declared type too.
    // Preserve that metadata without interpreting a printed declaration.
    auto on_type = annotations(type);
    for (auto& value : on_type) result.push_back(std::move(value));
    return result;
}

std::optional<BuiltinKind> builtin_kind(std::string_view name) noexcept {
    constexpr std::array values{
        std::pair{"void", BuiltinKind::void_type}, std::pair{"boolean", BuiltinKind::boolean},
        std::pair{"byte", BuiltinKind::byte}, std::pair{"char", BuiltinKind::character},
        std::pair{"int", BuiltinKind::integer}, std::pair{"long", BuiltinKind::long_integer},
        std::pair{"float", BuiltinKind::floating}, std::pair{"double", BuiltinKind::double_precision},
        std::pair{"String", BuiltinKind::string}, std::pair{"IBinder", BuiltinKind::binder},
        std::pair{"FileDescriptor", BuiltinKind::file_descriptor},
        std::pair{"ParcelFileDescriptor", BuiltinKind::parcel_file_descriptor},
        std::pair{"ParcelableHolder", BuiltinKind::parcelable_holder},
        std::pair{"CharSequence", BuiltinKind::char_sequence},
        std::pair{"List", BuiltinKind::list}, std::pair{"Map", BuiltinKind::map},
    };
    for (const auto& [candidate, kind] : values) if (name == candidate) return kind;
    return std::nullopt;
}

std::string_view builtin_descriptor(BuiltinKind kind) noexcept {
    switch (kind) {
    case BuiltinKind::void_type: return "V";
    case BuiltinKind::boolean: return "Z";
    case BuiltinKind::byte: return "B";
    case BuiltinKind::character: return "C";
    case BuiltinKind::integer: return "I";
    case BuiltinKind::long_integer: return "J";
    case BuiltinKind::floating: return "F";
    case BuiltinKind::double_precision: return "D";
    case BuiltinKind::string: return "Ljava/lang/String;";
    case BuiltinKind::binder: return "Landroid/os/IBinder;";
    case BuiltinKind::file_descriptor: return "Ljava/io/FileDescriptor;";
    case BuiltinKind::parcel_file_descriptor: return "Landroid/os/ParcelFileDescriptor;";
    case BuiltinKind::parcelable_holder: return "Landroid/os/ParcelableHolder;";
    case BuiltinKind::char_sequence: return "Ljava/lang/CharSequence;";
    case BuiltinKind::list: return "Ljava/util/List;";
    case BuiltinKind::map: return "Ljava/util/Map;";
    case BuiltinKind::defined: return {};
    }
    return {};
}

std::string_view boxed_descriptor(std::string_view primitive) noexcept {
    constexpr std::array values{
        std::pair{"Z", "Ljava/lang/Boolean;"}, std::pair{"B", "Ljava/lang/Byte;"},
        std::pair{"C", "Ljava/lang/Character;"}, std::pair{"I", "Ljava/lang/Integer;"},
        std::pair{"J", "Ljava/lang/Long;"}, std::pair{"F", "Ljava/lang/Float;"},
        std::pair{"D", "Ljava/lang/Double;"},
    };
    for (const auto& [descriptor, boxed] : values) if (primitive == descriptor) return boxed;
    return primitive;
}

class Normalizer final {
public:
    Normalizer(const Schema& schema, SourceSet sources) noexcept : schema_(schema) {
        model_.sources = std::move(sources);
    }

    [[nodiscard]] std::expected<Model, NormalizeError> run() noexcept {
        declarations_ = schema_.types().AllDefinedTypes();
        std::ranges::sort(declarations_, [](const AidlDefinedType* left, const AidlDefinedType* right) noexcept {
            return left->GetCanonicalName() < right->GetCanonicalName();
        });
        model_.declarations.resize(declarations_.size());
        for (std::size_t index = 0; index < declarations_.size(); ++index) {
            const auto& declaration = *declarations_[index];
            if (!indices_.emplace(declaration.GetCanonicalName(), index).second) {
                return fail(NormalizeErrorCode::invalid_ast(), declaration, "Duplicate canonical declaration");
            }
        }
        // Establish every declaration's identity before resolving use sites.
        for (std::size_t index = 0; index < declarations_.size(); ++index) {
            auto result = identity(*declarations_[index], model_.declarations[index]);
            if (!result) return std::unexpected(std::move(result.error()));
        }
        for (std::size_t index = 0; index < declarations_.size(); ++index) {
            current_declaration_ = declarations_[index]->GetCanonicalName();
            current_member_.clear();
            auto result = contents(*declarations_[index], model_.declarations[index]);
            if (!result) return std::unexpected(std::move(result.error()));
            if (model_.declarations[index].kind == DeclarationKind::opaque) {
                const auto& value = model_.declarations[index];
                model_.external_codecs.push_back({index, value.canonical_name,
                                                  value.java_class_descriptor, value.source});
            }
        }
        for (const auto* root : schema_.roots()) {
            for (const auto& declaration : root->DefinedTypes()) {
                const auto found = indices_.find(declaration->GetCanonicalName());
                if (found == indices_.end()) {
                    return fail(NormalizeErrorCode::invalid_ast(), *declaration, "Root is absent from resolved declarations");
                }
                model_.roots.push_back(found->second);
            }
        }
        return std::move(model_);
    }

private:
    std::unexpected<NormalizeError> fail(NormalizeErrorCode code, const AidlNode& node,
                                         std::string message) const noexcept {
        return std::unexpected(NormalizeError{code, current_declaration_, current_member_,
                                               location(node), std::move(message)});
    }

    [[nodiscard]] std::expected<void, NormalizeError> identity(const AidlDefinedType& source,
                                                 Declaration& result) noexcept {
        current_declaration_ = source.GetCanonicalName();
        result.canonical_name = current_declaration_;
        result.package = source.GetPackage();
        result.source = location(source);
        result.annotations = annotations(source);
        const auto class_offset = result.package.empty() ? 0 : result.package.size() + 1;
        if (result.canonical_name.size() <= class_offset ||
            (!result.package.empty() && !result.canonical_name.starts_with(result.package + "."))) {
            return fail(NormalizeErrorCode::invalid_ast(), source, "Canonical name does not match the resolved package");
        }
        const auto class_name = result.canonical_name.substr(class_offset);
        std::size_t begin = 0;
        for (auto end = class_name.find('.'); end != std::string::npos; end = class_name.find('.', begin)) {
            result.enclosing_names.push_back(class_name.substr(begin, end - begin));
            begin = end + 1;
        }
        result.name = class_name.substr(begin);
        auto java_package = result.package;
        std::ranges::replace(java_package, '.', '/');
        auto java_class = class_name;
        std::ranges::replace(java_class, '.', '$');
        result.java_class_descriptor = "L" + java_package + (java_package.empty() ? "" : "/") + java_class + ";";
        if (const auto* parent = source.GetParentType()) {
            const auto found = indices_.find(parent->GetCanonicalName());
            if (found == indices_.end()) return fail(NormalizeErrorCode::invalid_ast(), source, "Missing parent declaration");
            result.parent = found->second;
        }
        for (const auto& nested : source.GetNestedTypes()) {
            const auto found = indices_.find(nested->GetCanonicalName());
            if (found == indices_.end()) return fail(NormalizeErrorCode::invalid_ast(), *nested, "Missing nested declaration");
            result.nested.push_back(found->second);
        }
        if (source.AsInterface()) {
            result.kind = DeclarationKind::interface;
            result.binder_descriptor = source.AsInterface()->GetDescriptor();
        } else if (source.AsEnumDeclaration()) {
            result.kind = DeclarationKind::enumeration;
        } else if (source.AsUnionDeclaration()) {
            result.kind = DeclarationKind::union_type;
        } else if (source.AsStructuredParcelable()) {
            result.kind = DeclarationKind::record;
        } else if (source.AsUnstructuredParcelable()) {
            result.kind = DeclarationKind::opaque;
        } else {
            return fail(NormalizeErrorCode::unsupported_type(), source, "Unsupported resolved declaration kind");
        }
        if (const auto* parameterizable = source.AsParameterizable(); parameterizable && parameterizable->IsGeneric()) {
            for (const auto& parameter : parameterizable->GetTypeParameters()) {
                if (!parameter->GetAnnotations().empty()) {
                    return fail(NormalizeErrorCode::unsupported_type(), *parameter,
                                "Annotated type parameters are not represented by this model");
                }
                result.type_parameters.push_back(parameter->GetName());
            }
        }
        return {};
    }

    [[nodiscard]] std::expected<TypeUse, NormalizeError> type_use(const AidlTypeSpecifier& source,
                                                   bool generic_argument = false) noexcept {
        if (!source.IsResolved()) return fail(NormalizeErrorCode::unresolved_type(), source, "Unresolved type use");
        TypeUse result;
        result.canonical_name = source.GetName();
        result.nullable = source.IsNullable();
        result.heap_nullable = source.IsHeapNullable();
        result.utf8_in_cpp = source.IsUtf8InCpp();
        result.annotations = annotations(source);
        if (const auto kind = builtin_kind(result.canonical_name)) {
            result.builtin = *kind;
            result.java_descriptor = builtin_descriptor(*kind);
        } else {
            const auto* declared = source.GetDefinedType();
            const auto found = indices_.find(result.canonical_name);
            if (!declared || found == indices_.end()) {
                return fail(NormalizeErrorCode::unresolved_type(), source, "Type has no resolved declaration or supported builtin");
            }
            result.declaration = found->second;
            if (const auto* enumeration = declared->AsEnumDeclaration()) {
                auto backing = type_use(enumeration->GetBackingType());
                if (!backing) return std::unexpected(std::move(backing.error()));
                result.java_descriptor = std::move(backing->java_descriptor);
            } else {
                result.java_descriptor = model_.declarations[found->second].java_class_descriptor;
            }
        }
        if (source.IsGeneric()) {
            for (const auto& argument : source.GetTypeParameters()) {
                auto value = type_use(*argument, true);
                if (!value) return std::unexpected(std::move(value.error()));
                result.arguments.push_back(std::move(*value));
            }
        }
        if (source.IsFixedSizeArray()) {
            result.array = ArrayKind::fixed;
            result.fixed_dimensions = source.GetFixedSizeArrayDimensions();
            result.java_descriptor.insert(0, result.fixed_dimensions.size(), '[');
        } else if (source.IsDynamicArray()) {
            result.array = ArrayKind::dynamic;
            result.java_descriptor.insert(result.java_descriptor.begin(), '[');
        } else if (generic_argument) {
            // Java boxes primitive and enum backing types in generic arguments.
            // Arrays keep their reference descriptor, including primitive arrays.
            result.java_descriptor = boxed_descriptor(result.java_descriptor);
        }
        return result;
    }

    [[nodiscard]] std::expected<Constant, NormalizeError> constant(const AidlTypeSpecifier& type,
                                                     const AidlConstantValue& source) noexcept {
        if (!source.Evaluate()) return fail(NormalizeErrorCode::invalid_constant(), source, "Constant evaluation failed");
        Constant result;
        result.expression = source.ValueString(type, AidlConstantValueDecorator);
        if (result.expression.empty()) return fail(NormalizeErrorCode::invalid_constant(), source, "Constant has no valid upstream value");
        switch (source.GetType()) {
        case AidlConstantValue::Type::BOOLEAN:
            if (type.GetName() == "boolean") result.scalar = source.EvaluatedValue<bool>();
            else result.scalar = static_cast<std::int64_t>(source.EvaluatedValue<bool>());
            break;
        case AidlConstantValue::Type::INT8:
        case AidlConstantValue::Type::INT32:
        case AidlConstantValue::Type::INT64:
            if (type.GetName() == "boolean") result.scalar = source.EvaluatedValue<std::int64_t>() != 0;
            else result.scalar = source.EvaluatedValue<std::int64_t>();
            break;
        case AidlConstantValue::Type::FLOATING:
            result.scalar = type.GetName() == "float" ?
                static_cast<double>(source.EvaluatedValue<float>()) : source.EvaluatedValue<double>();
            break;
        case AidlConstantValue::Type::ARRAY:
            if (!type.IsArray()) return fail(NormalizeErrorCode::invalid_constant(), source, "Array constant has a non-array type");
            for (std::size_t index = 0; index < source.Size(); ++index) {
                std::expected<Constant, NormalizeError> value;
                type.ViewAsArrayBase([&](const AidlTypeSpecifier& element) noexcept {
                    value = constant(element, source.ValueAt(index));
                });
                if (!value) return std::unexpected(std::move(value.error()));
                result.elements.push_back(std::move(*value));
            }
            break;
        case AidlConstantValue::Type::STRING:
        case AidlConstantValue::Type::CHARACTER:
            // Keep upstream escaping; do not parse printed literals ourselves.
            break;
        default:
            return fail(NormalizeErrorCode::invalid_constant(), source, "Constant did not reduce to a supported value");
        }
        return result;
    }

    [[nodiscard]] std::expected<Method, NormalizeError> method(const AidlMethod& source) noexcept {
        current_member_ = source.GetName();
        if (source.GetId() < 0) return fail(NormalizeErrorCode::invalid_ast(), source, "Method ID was not assigned");
        Method result;
        result.name = source.GetName();
        result.aidl_id = static_cast<std::uint32_t>(source.GetId());
        result.explicit_id = source.HasId();
        result.oneway = source.IsOneway();
        result.user_defined = source.IsUserDefined();
        result.source = location(source);
        result.annotations = member_annotations(source, source.GetType());
        auto returned = type_use(source.GetType());
        if (!returned) return std::unexpected(std::move(returned.error()));
        result.result = std::move(*returned);
        result.reply_has_status_header = !result.oneway;
        result.reply_has_return_value = !result.oneway && result.result.builtin != BuiltinKind::void_type;
        result.reply_uses_return_value_flag = !result.oneway;
        result.java_descriptor = "(";
        for (const auto& argument : source.GetArguments()) {
            Argument value;
            value.name = argument->GetName();
            value.ordinal = result.arguments.size();
            value.source = location(*argument);
            value.annotations = member_annotations(*argument, argument->GetType());
            value.explicit_direction = argument->DirectionWasSpecified();
            auto type = type_use(argument->GetType());
            if (!type) return std::unexpected(std::move(type.error()));
            value.type = std::move(*type);
            switch (argument->GetDirection()) {
            case AidlArgument::IN_DIR: value.direction = Direction::in; break;
            case AidlArgument::OUT_DIR: value.direction = Direction::out; break;
            case AidlArgument::INOUT_DIR: value.direction = Direction::inout; break;
            default: return fail(NormalizeErrorCode::invalid_ast(), *argument, "Unknown argument direction");
            }
            if (argument->IsIn()) value.request_encoding = RequestEncoding::value;
            else if (value.type.array == ArrayKind::dynamic) value.request_encoding = RequestEncoding::array_length;
            value.in_reply = !result.oneway && argument->IsOut();
            result.java_descriptor += value.type.java_descriptor;
            result.arguments.push_back(std::move(value));
        }
        result.java_descriptor += ")" + result.result.java_descriptor;
        return result;
    }

    [[nodiscard]] std::expected<void, NormalizeError> contents(const AidlDefinedType& source,
                                                 Declaration& result) noexcept {
        for (const auto& field : source.GetFields()) {
            current_member_ = field->GetName();
            Field value;
            value.name = current_member_;
            value.ordinal = result.fields.size();
            value.source = location(*field);
            value.annotations = member_annotations(*field, field->GetType());
            value.explicit_default = field->IsDefaultUserSpecified();
            auto type = type_use(field->GetType());
            if (!type) return std::unexpected(std::move(type.error()));
            value.type = std::move(*type);
            if (const auto* initial = field->GetDefaultValue()) {
                auto default_value = constant(field->GetType(), *initial);
                if (!default_value) return std::unexpected(std::move(default_value.error()));
                value.default_value = std::move(*default_value);
            }
            result.fields.push_back(std::move(value));
        }
        for (const auto& item : source.GetConstantDeclarations()) {
            current_member_ = item->GetName();
            auto type = type_use(item->GetType());
            if (!type) return std::unexpected(std::move(type.error()));
            auto value = constant(item->GetType(), item->GetValue());
            if (!value) return std::unexpected(std::move(value.error()));
            result.constants.push_back({item->GetName(), std::move(*type), std::move(*value), location(*item)});
        }
        for (const auto& item : source.GetMethods()) {
            auto value = method(*item);
            if (!value) return std::unexpected(std::move(value.error()));
            result.methods.push_back(std::move(*value));
        }
        if (const auto* enumeration = source.AsEnumDeclaration()) {
            auto backing = type_use(enumeration->GetBackingType());
            if (!backing) return std::unexpected(std::move(backing.error()));
            result.enum_backing_type = std::move(*backing);
            for (const auto& item : enumeration->GetEnumerators()) {
                current_member_ = item->GetName();
                const auto* value = item->GetValue();
                if (!value || !value->Evaluate() ||
                    (value->GetType() != AidlConstantValue::Type::BOOLEAN &&
                     value->GetType() != AidlConstantValue::Type::INT8 &&
                     value->GetType() != AidlConstantValue::Type::INT32 &&
                     value->GetType() != AidlConstantValue::Type::INT64)) {
                    return fail(NormalizeErrorCode::invalid_constant(), *item, "Enum value did not evaluate to an integer");
                }
                const auto number = value->GetType() == AidlConstantValue::Type::BOOLEAN ?
                    static_cast<std::int64_t>(value->EvaluatedValue<bool>()) :
                    value->EvaluatedValue<std::int64_t>();
                result.enumerators.push_back({item->GetName(), number,
                                              item->IsValueUserSpecified(), location(*item)});
            }
        }
        return {};
    }

    const Schema& schema_;
    Model model_;
    std::vector<const AidlDefinedType*> declarations_;
    std::map<std::string, std::size_t, std::less<>> indices_;
    std::string current_declaration_;
    std::string current_member_;
};

} // namespace

std::expected<Model, NormalizeError> normalize(const Schema& schema, SourceSet sources) noexcept {
    return Normalizer{schema, std::move(sources)}.run();
}

} // namespace jl::tools::aidl::codegen
