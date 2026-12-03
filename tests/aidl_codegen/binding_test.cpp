#include "tests/aidl_codegen/exercise_bindings.hpp"
#include "tests/aidl_codegen/exercise_bindings_llvm.hpp"
#include "tests/aidl_codegen/arrays_bindings.hpp"
#include "tests/aidl_codegen/arrays_bindings_llvm.hpp"
#include "tests/aidl_codegen/service16_bindings_llvm.hpp"
#include "tests/aidl_codegen/service17_bindings_llvm.hpp"

#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/LLVMContext.h>

#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <cstdio>
#include <exception>
#include <limits>
#include <string_view>
#include <vector>

namespace {
namespace detail = backend::android17::os::detail;
namespace exercise = backend::android17::os::generated::nexercise;
namespace arrays = backend::android17::os::generated::narrays;
namespace older = backend::android17::os::generated::nservice16;
namespace newer = backend::android17::os::generated::nservice17;

int checks = 0;
int failures = 0;

bool check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
    return condition;
}

struct MutableSchema {
    detail::CodecSchemaBinding schema;
    std::vector<detail::CodecTypeBinding> types;
    std::vector<std::vector<detail::CodecFieldBinding>> fields;
    std::vector<detail::CodecOperationBinding> operations;

    explicit MutableSchema(const detail::CodecSchemaBinding& source) noexcept
        : schema(source), types(source.types.begin(), source.types.end()), fields(types.size()),
          operations(source.operations.begin(), source.operations.end()) {
        for (std::size_t index = 0; index < types.size(); ++index)
            fields[index].assign(types[index].fields.begin(), types[index].fields.end());
        refresh();
    }

    void refresh() noexcept {
        fields.resize(types.size());
        for (std::size_t index = 0; index < types.size(); ++index) types[index].fields = fields[index];
        schema.types = types;
        schema.operations = operations;
    }

    [[nodiscard]] std::uint32_t find(detail::CodecTypeKind kind) const noexcept {
        const auto found = std::ranges::find(types, kind, &detail::CodecTypeBinding::kind);
        if (found == types.end()) std::terminate();
        return static_cast<std::uint32_t>(found - types.begin());
    }

    [[nodiscard]] detail::CodecFieldBinding& field(detail::CodecFieldRole role) noexcept {
        for (auto& record : fields) {
            const auto found = std::ranges::find(record, role, &detail::CodecFieldBinding::role);
            if (found != record.end()) return *found;
        }
        std::terminate();
    }

    [[nodiscard]] detail::CodecOperationBinding& operation(detail::CodecOperationRole role) noexcept {
        const auto found = std::ranges::find(operations, role, &detail::CodecOperationBinding::role);
        if (found == operations.end()) std::terminate();
        return *found;
    }
};

template<std::invocable<MutableSchema&> Mutation>
void reject_schema(const detail::CodecSchemaBinding& source, Mutation mutate,
                   const char* message) noexcept {
    MutableSchema changed{source};
    mutate(changed);
    changed.refresh();
    llvm::LLVMContext context;
    const llvm::DataLayout layout{"e-p:64:64-i64:64-n8:16:32:64-S128"};
    check(!detail::build_codec_llvm_bindings(changed.schema, context, layout), message);
}

void malformed_metadata() noexcept {
    using Kind = detail::CodecTypeKind;
    using Role = detail::CodecOperationRole;
    reject_schema(arrays::schema, [](auto& value) noexcept { value.schema.schema_id = std::string_view{"a", 1}; },
                  "short schema identity is rejected");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.schema.schema_id = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
    }, "uppercase schema identity is rejected");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.schema.schema_id = "gggggggggggggggggggggggggggggggggggggggggggggggggggggggggggggggg";
    }, "nonhex schema identity is rejected");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.types.clear(); }, "empty native type table is rejected");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.types.resize(8193); }, "type table allocation is bounded");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.operations.resize(4097); }, "operation table allocation is bounded");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.fields[value.find(Kind::record)].resize(4097); },
                  "individual record field count is bounded");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        const auto record = value.find(Kind::record);
        const auto type = value.types[record];
        const auto field = value.fields[record].front();
        for (std::size_t index = 0; index < 17; ++index) {
            value.types.push_back(type);
            value.fields.emplace_back(4096, field);
        }
    }, "aggregate record field count is bounded");
    for (const auto kind : {Kind::optional, Kind::dynamic_array, Kind::fixed_array}) {
        const auto& source = kind == Kind::optional ? exercise::schema : arrays::schema;
        reject_schema(source, [kind](auto& value) noexcept { value.types[value.find(kind)].element_type = detail::no_codec_type; },
                      "sequence and optional elements require an in-range type reference");
        reject_schema(source, [kind](auto& value) noexcept {
            const auto sequence = value.find(kind);
            value.types[sequence].element_type = static_cast<std::uint32_t>(value.types.size());
            value.types.push_back(detail::CodecTypeBinding{});
        }, "sequence and optional elements cannot reference void");
    }
    reject_schema(arrays::schema, [](auto& value) noexcept { value.types.front().kind = static_cast<Kind>(99); },
                  "unknown type domain is rejected before LLVM");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types.front().framing = static_cast<detail::CodecRecordFraming>(99);
    }, "unknown framing domain is rejected");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::dynamic_array)].sequence_encoding = static_cast<detail::CodecSequenceEncoding>(99);
    }, "unknown sequence domain is rejected");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.field(detail::CodecFieldRole::value).role = static_cast<detail::CodecFieldRole>(99);
    }, "unknown field role is rejected");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.field(detail::CodecFieldRole::value).default_kind = static_cast<detail::CodecDefaultKind>(99);
    }, "unknown default domain is rejected");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.operations.front().role = static_cast<Role>(99); },
                  "unknown operation role is rejected");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.types[value.find(Kind::fixed_array)].element_count = 0; },
                  "zero fixed extent is rejected");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::fixed_array)].element_count = std::numeric_limits<std::uint32_t>::max();
    }, "fixed extent cannot truncate into a signed Parcel length");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        const auto element = value.types[value.find(Kind::fixed_array)].element_type;
        value.types[element].size = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max());
    }, "fixed array allocation size cannot overflow native address arithmetic");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        const auto element = value.types[value.find(Kind::dynamic_array)].element_type;
        value.types[element].size = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) + 1;
    }, "sequence element size cannot truncate into the signed native count ABI");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.types.front().alignment = 3; },
                  "C alignment must be a power of two");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.types[value.find(Kind::integer)].nullable = true; },
                  "nullable scalar requires an explicit pointer representation");
    reject_schema(exercise::schema, [](auto& value) noexcept { value.types[value.find(Kind::optional)].nullable = false; },
                  "optional pointer must retain nullable metadata");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::integer)].framing = detail::CodecRecordFraming::sized_parcelable;
    }, "primitive cannot carry sized Parcelable framing");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::record)].framing = detail::CodecRecordFraming::union_tag;
    }, "record cannot use union tag framing");
    reject_schema(exercise::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::union_type)].framing = detail::CodecRecordFraming::none;
    }, "union cannot omit tag framing");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::dynamic_array)].sequence_encoding = detail::CodecSequenceEncoding::none;
    }, "dynamic sequence cannot omit its wire encoding");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::dynamic_array)].sequence_encoding = detail::CodecSequenceEncoding::string_list;
    }, "String List must contain strings");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::dynamic_array)].sequence_encoding = detail::CodecSequenceEncoding::typed_list;
    }, "typed List must contain Parcelable values");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::fixed_array)].sequence_encoding = detail::CodecSequenceEncoding::value_list;
    }, "fixed array cannot become a List through metadata");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::integer)].sequence_encoding = detail::CodecSequenceEncoding::array;
    }, "scalar cannot carry array wire encoding");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.types[value.find(Kind::enumeration)].element_type = value.find(Kind::floating);
    }, "enum backing must be an AIDL signed integer type");
    reject_schema(exercise::schema, [](auto& value) noexcept {
        auto& fields = value.fields[value.find(Kind::union_type)];
        fields[1].ordinal = fields.front().ordinal;
    }, "union alternatives require unique wire tags");
    reject_schema(exercise::schema, [](auto& value) noexcept {
        value.fields[value.find(Kind::union_type)].front().ordinal = std::numeric_limits<std::uint32_t>::max();
    }, "union tag must fit its signed wire representation");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.field(detail::CodecFieldRole::value).type = detail::no_codec_type;
    }, "field type reference must be in range");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.field(detail::CodecFieldRole::value).offset = std::numeric_limits<std::size_t>::max();
    }, "field offset cannot escape its C record");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        auto& fields = value.fields[value.find(Kind::record)];
        fields[1].offset = fields[0].offset;
    }, "record members cannot overlap and conceal overflowing aggregate storage");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.field(detail::CodecFieldRole::output_array_length).source_type = detail::no_codec_type;
    }, "output array length must retain its original source type");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.field(detail::CodecFieldRole::return_value).source_type = value.find(Kind::integer);
    }, "synthetic result type must agree with its source type");
    for (const auto kind : {detail::CodecDefaultKind::floating, detail::CodecDefaultKind::string, detail::CodecDefaultKind::null_value}) {
        reject_schema(arrays::schema, [kind](auto& value) noexcept {
            value.fields[value.find(Kind::record)].front().default_kind = kind;
        }, "field default representation must match its native scalar type");
    }
    reject_schema(arrays::schema, [](auto& value) noexcept {
        auto& fields = value.fields[value.find(Kind::record)];
        const auto field = std::ranges::find(fields, value.find(Kind::floating), &detail::CodecFieldBinding::type);
        field->default_bits = std::numeric_limits<std::uint64_t>::max();
    }, "binary32 default must not silently truncate high bits");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.operations.front().status_header = true; },
                  "request cannot write a reply status header");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.operation(Role::read_reply).status_header = false; },
                  "reply cannot omit its status header");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.operation(Role::write_reply).return_value_flag = false; },
                  "reply must retain Parcelable return-value semantics");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.operation(Role::write_reply).oneway = true; },
                  "oneway operation cannot have a reply");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.operation(Role::read_value).oneway = true; },
                  "standalone Parcelable operation cannot be oneway");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.operations.front().binder_descriptor = {}; },
                  "request requires its exact Binder descriptor");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.operations.front().type = value.find(Kind::record);
    }, "method payload cannot use sized Parcelable framing");
    reject_schema(exercise::schema, [](auto& value) noexcept { value.operations.front().oneway = true; },
                  "oneway request cannot coexist with twoway operations for the same method");
    reject_schema(arrays::schema, [](auto& value) noexcept { ++value.operations.front().source_method_id; },
                  "operations for one method must preserve the same AIDL ID");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.operations.front().binder_descriptor = "different.interface"; },
                  "operations for one method must preserve the same Binder descriptor");
    reject_schema(arrays::schema, [](auto& value) noexcept { value.operations.front().java_descriptor = "()V"; },
                  "operations for one method must preserve the same Java signature");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        const auto other = std::ranges::find_if(value.operations, [&](const auto& operation) noexcept {
            return operation.role == Role::read_request && operation.method != value.operations.front().method;
        });
        value.operations.front().type = other->type;
    }, "read and write sides of one method cannot use different C payload records");
    reject_schema(arrays::schema, [](auto& value) noexcept {
        value.operations.resize(1);
        value.operations.front().oneway = true;
    }, "oneway request cannot carry a requested output-array length");

    MutableSchema unsupported{arrays::schema};
    unsupported.fields[unsupported.find(Kind::record)].front().default_kind = detail::CodecDefaultKind::unsupported;
    unsupported.refresh();
    llvm::LLVMContext context;
    const llvm::DataLayout layout{"e-p:64:64-i64:64-n8:16:32:64-S128"};
    check(detail::build_codec_llvm_bindings(unsupported.schema, context, layout).has_value(),
          "recognized unsupported defaults remain available for explicit selected-codec rejection");
}

void recursive_layouts() noexcept {
    struct Node { Node* next; };
    std::array<detail::CodecFieldBinding, 1> fields{{{"next", "LNode;", 1, 0, 0, offsetof(Node, next)}}};
    std::array<detail::CodecTypeBinding, 2> types{{
        {"Node", "LNode;", detail::CodecTypeKind::record, detail::no_codec_type, 0, false,
         detail::CodecRecordFraming::none, fields, sizeof(Node), alignof(Node)},
        {"Node", "LNode;", detail::CodecTypeKind::optional, 0, 0, true,
         detail::CodecRecordFraming::none, {}, sizeof(Node*), alignof(Node*)},
    }};
    auto schema = exercise::schema;
    schema.types = types;
    schema.operations = {};
    llvm::LLVMContext context;
    const llvm::DataLayout layout{"e-p:64:64-i64:64-n8:16:32:64-S128"};
    check(detail::build_codec_llvm_bindings(schema, context, layout).has_value(),
          "recursive records through nullable pointers have a finite C layout");
    fields.front().type = 0;
    check(!detail::build_codec_llvm_bindings(schema, context, layout),
          "recursive by-value records are rejected before LLVM construction");

    constexpr std::size_t chain_length = 130;
    std::vector<std::array<detail::CodecFieldBinding, 1>> chain_fields(chain_length);
    std::vector<detail::CodecTypeBinding> chain(chain_length);
    for (bool reverse : {false, true}) {
        for (std::size_t index = 0; index < chain.size(); ++index) {
            const auto next = reverse ? index + 1 : index - 1;
            const bool leaf = reverse ? index == chain.size() - 1 : index == 0;
            chain_fields[index] = {{{"next", "LNode;", static_cast<std::uint32_t>(next), 0, 0, 0}}};
            chain[index] = {"Nested", "LNested;", leaf ? detail::CodecTypeKind::integer : detail::CodecTypeKind::record,
                detail::no_codec_type, 0, false, detail::CodecRecordFraming::none,
                leaf ? std::span<const detail::CodecFieldBinding>{} : std::span{chain_fields[index]},
                sizeof(std::int32_t), alignof(std::int32_t)};
        }
        schema.types = chain;
        check(!detail::build_codec_llvm_bindings(schema, context, layout),
              "deep native value graphs are bounded regardless of metadata ordering");
    }
}

void layouts() noexcept {
    llvm::LLVMContext context;
    // Both supported Android ABIs and the host use 64-bit pointers and this
    // scalar layout for the generated records. Native target builds separately
    // compile these same sizeof/offsetof expressions with their NDK headers.
    const llvm::DataLayout layout{"e-p:64:64-i64:64-n8:16:32:64-S128"};
    for (const auto* schema : {&exercise::schema, &arrays::schema, &older::schema, &newer::schema}) {
        const auto bindings = detail::build_codec_llvm_bindings(*schema, context, layout);
        if (!check(bindings.has_value(), "real LLVM accepts every compiled C record layout")) {
            std::fprintf(stderr, "type=%u: %.*s\n", bindings.error().type,
                static_cast<int>(bindings.error().message.size()), bindings.error().message.data());
            continue;
        }
        check(bindings->types.size() == schema->types.size(), "each semantic type has an actual LLVM type");
        check(bindings->operations.size() == schema->operations.size(), "each native operation has an LLVM signature");
        for (std::size_t index = 0; index < schema->operations.size(); ++index) {
            auto* function = bindings->operations[index];
            check(function->getReturnType()->isIntegerTy(32) && function->getNumParams() == 2 &&
                  function->getParamType(0)->isPointerTy() && function->getParamType(1)->isPointerTy() &&
                  !function->isVarArg(), "native signatures are fixed C status(call*, typed-record*) calls");
        }
    }
    const llvm::DataLayout wrong_pointer_width{"e-p:32:32-i64:64-n8:16:32-S128"};
    check(!detail::build_codec_llvm_bindings(exercise::schema, context, wrong_pointer_width),
          "host C layout cannot silently stand in for a different target pointer ABI");
    auto changed = exercise::schema;
    ++changed.abi_version;
    check(!detail::build_codec_llvm_bindings(changed, context, layout), "unknown ABI version is rejected");
    changed = exercise::schema;
    std::vector types(changed.types.begin(), changed.types.end());
    const auto record = std::ranges::find_if(types, [](const auto& type) noexcept {
        return type.kind == detail::CodecTypeKind::record && !type.fields.empty();
    });
    if (check(record != types.end(), "generated schema contains a structured record")) {
        std::vector fields(record->fields.begin(), record->fields.end());
        ++fields.front().offset;
        record->fields = fields;
        changed.types = types;
        check(!detail::build_codec_llvm_bindings(changed, context, layout),
              "LLVM rejects a tampered generated member offset even when overall sizes agree");
    }
}

void semantics() noexcept {
    std::size_t oneway = 0;
    for (const auto& operation : exercise::schema.operations) {
        if (operation.method != "notifySamples") continue;
        ++oneway;
        check(operation.oneway && !operation.status_header && !operation.return_value_flag &&
              (operation.role == detail::CodecOperationRole::read_request ||
               operation.role == detail::CodecOperationRole::write_request),
              "oneway metadata has no reply status or return-value path");
        check(operation.source_method_id == 12, "source method ID excludes the Binder transaction offset");
    }
    check(oneway == 2, "oneway has one read and one write request entry");
    const auto has_access = [](const auto& schema) noexcept {
        return std::ranges::any_of(schema.operations, [](const auto& operation) noexcept {
            return operation.method == "checkServiceAccess";
        });
    };
    check(!has_access(older::schema) && has_access(newer::schema), "actual Android source-version differences survive code generation");
    check(older::schema.schema_id != newer::schema.schema_id, "different interface schemas cannot share a module identity");

    bool saw_length = false;
    bool saw_string_list = false;
    bool saw_typed_list = false;
    bool saw_nested_fixed = false;
    bool saw_result_collision = false;
    bool saw_nullable_string_element = false;
    for (const auto& type : arrays::schema.types) {
        saw_string_list |= type.sequence_encoding == detail::CodecSequenceEncoding::string_list;
        saw_typed_list |= type.sequence_encoding == detail::CodecSequenceEncoding::typed_list;
        if ((type.kind == detail::CodecTypeKind::dynamic_array || type.kind == detail::CodecTypeKind::fixed_array) &&
            arrays::schema.types[type.element_type].kind == detail::CodecTypeKind::string) {
            saw_nullable_string_element = true;
            check(arrays::schema.types[type.element_type].nullable,
                  "Java string sequences preserve null elements independently of container nullability");
        }
        if (type.kind == detail::CodecTypeKind::fixed_array && type.element_count == 2 &&
            arrays::schema.types[type.element_type].kind == detail::CodecTypeKind::fixed_array &&
            arrays::schema.types[type.element_type].element_count == 3) saw_nested_fixed = true;
        if (type.canonical_name == "codec.fixture.IArrays.collision$reply") {
            saw_result_collision = true;
            check(type.fields.size() == 2 && type.fields[0].name == "return_value" && type.fields[1].name == "return_value" &&
                  type.fields[0].role == detail::CodecFieldRole::return_value && type.fields[1].role == detail::CodecFieldRole::value &&
                  type.fields[0].offset != type.fields[1].offset,
                  "synthetic result and identically named output argument have distinct C members");
        }
        for (const auto& field : type.fields) {
            if (field.role == detail::CodecFieldRole::output_array_length) {
                saw_length = true;
                check(field.ordinal == 0 && arrays::schema.types[field.type].kind == detail::CodecTypeKind::integer &&
                      arrays::schema.types[field.source_type].kind == detail::CodecTypeKind::dynamic_array,
                      "out array length is an explicit request scalar tied to its original argument type");
            }
            if (type.canonical_name != "codec.fixture.IArrays.Item") continue;
            if (field.name == "count") check(field.default_kind == detail::CodecDefaultKind::integer && field.default_bits == 7,
                                             "nonzero field defaults remain exact integers");
            if (field.name == "ratio") check(field.default_kind == detail::CodecDefaultKind::floating &&
                field.default_bits == std::bit_cast<std::uint32_t>(2.5F), "float default preserves exact binary32 bits");
            if (field.name == "precise") check(field.default_kind == detail::CodecDefaultKind::floating &&
                field.default_bits == std::bit_cast<std::uint64_t>(-1.5), "double default preserves exact binary64 bits");
            if (field.name == "label") check(field.default_kind == detail::CodecDefaultKind::string &&
                field.default_text == "hello world", "string default retains the validated text without source quotes");
            if (field.name == "code") check(field.default_kind == detail::CodecDefaultKind::integer && field.default_bits == 'x',
                                            "character default preserves its scalar value");
            if (field.name == "mode") check(field.default_kind == detail::CodecDefaultKind::integer && field.default_bits == 7,
                                            "enum default preserves its resolved backing value");
        }
    }
    check(saw_length, "generated model includes requested output-array length");
    check(saw_string_list && saw_typed_list, "string/typed List wire encodings remain distinct from arrays");
    check(saw_nested_fixed, "multidimensional arrays preserve each dimension instead of flattening wire metadata");
    check(saw_result_collision, "generated C compiles a legal return_value output argument");
    check(saw_nullable_string_element, "generated sequence fixture exercises nullable string elements");
    for (const auto& operation : arrays::schema.operations) {
        if (!operation.method.empty()) check(operation.binder_descriptor == "codec.fixture.runtime.IArrays",
                                            "Binder descriptor override remains separate from Java class identity");
    }
}

} // namespace

int main() noexcept {
    layouts();
    semantics();
    malformed_metadata();
    recursive_layouts();
    std::printf("Generated LLVM bindings: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
