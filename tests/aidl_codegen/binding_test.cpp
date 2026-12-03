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
#include <bit>
#include <cstdio>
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
    std::printf("Generated LLVM bindings: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
