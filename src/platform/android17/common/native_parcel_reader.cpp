#include "common/native_parcel_reader.h"

#include <optional>

namespace execapp {
namespace {

struct ReadContext {
    parcel_wire::Reader& reader;
    const parcel_wire::Limits& limits;
    std::optional<parcel_wire::Error> error;
    int32_t field_start = 0;
    bool has_bounds = false;
    parcel_wire::Rect bounds{};
};

std::string Field(const NativeParcelProgram& program, uint32_t instruction) noexcept {
    if (instruction < program.fields.size() && !program.fields[instruction].empty())
        return program.fields[instruction];
    return program.name + ".instruction[" + std::to_string(instruction) + "]";
}

template <NativeParcelRead Operation>
parcel_wire::ReadResult<parcel_wire::Value>
ReadValue(ReadContext& context, uint32_t flags) noexcept {
    using namespace parcel_wire;
    auto& reader = context.reader;
    const auto& limits = context.limits;
    if constexpr (Operation == NativeParcelRead::I32) return Read32(reader).transform(Number);
    else if constexpr (Operation == NativeParcelRead::I64) return Read64(reader).transform(Number);
    else if constexpr (Operation == NativeParcelRead::Boolean) {
        return Boolean(reader).transform([](bool value) noexcept { return Number(value ? 1 : 0); });
    } else if constexpr (Operation == NativeParcelRead::String8) return String(reader, 1, limits);
    else if constexpr (Operation == NativeParcelRead::String16) return String(reader, 2, limits);
    else if constexpr (Operation == NativeParcelRead::String8Array) return Strings(reader, 1, limits, false);
    else if constexpr (Operation == NativeParcelRead::String16Array) return Strings(reader, 2, limits, false);
    else if constexpr (Operation == NativeParcelRead::String16Set) return Strings(reader, 2, limits, true);
    else if constexpr (Operation == NativeParcelRead::IntArray) return PrimitiveArray(reader, 4, limits.max_array_elements);
    else if constexpr (Operation == NativeParcelRead::LongArray) return PrimitiveArray(reader, 8, limits.max_array_elements);
    else if constexpr (Operation == NativeParcelRead::ByteArray) return PrimitiveArray(reader, 1, limits.max_blob_bytes);
    else if constexpr (Operation == NativeParcelRead::Bundle) {
        if (flags & ~kNativeBundleHasIntent)
            return std::unexpected(Error{.message = "unknown native Bundle flags"});
        return Bundle(reader, flags, limits);
    } else if constexpr (Operation == NativeParcelRead::PlainCharSequence) {
        return PlainCharSequence(reader, limits);
    } else if constexpr (Operation == NativeParcelRead::EmptyList) {
        return EmptyList(reader, limits);
    } else if constexpr (Operation == NativeParcelRead::NullableBoolean) {
        return NullableBoolean(reader);
    } else if constexpr (Operation == NativeParcelRead::Rect) {
        if (flags & ~kNativeCaptureRect)
            return std::unexpected(Error{.message = "unknown native Rect flags"});
        const auto rect = Rectangle(reader);
        if (!rect) return std::unexpected(rect.error());
        if (flags & kNativeCaptureRect) {
            if (context.has_bounds)
                return std::unexpected(Error{.message = "reader captured window bounds more than once"});
            context.bounds = *rect;
            context.has_bounds = true;
        }
        return Object(true);
    }
}

template <NativeParcelRead Operation>
int32_t Read(NativeParcelFrame* frame, uint32_t destination, uint32_t flags) noexcept {
    if (!frame || !frame->reader || !frame->values || destination >= frame->register_count)
        return static_cast<int32_t>(NativeParcelStatus::InvalidAbi);
    auto& context = *static_cast<ReadContext*>(frame->reader);
    context.field_start = context.reader.position();
    const auto value = ReadValue<Operation>(context, flags);
    if (!value) {
        context.error = value.error();
        if (value.error().native_status)
            frame->transport_status = *value.error().native_status;
        return static_cast<int32_t>(NativeParcelStatus::ReadFailure);
    }
    frame->values[destination] = {
        value->number, value->length,
        kNativeValueInitialized | (value->is_object ? kNativeValueObject : 0U)};
    return static_cast<int32_t>(NativeParcelStatus::Complete);
}

const NativeParcelApi kApi{
    kNativeParcelAbiVersion, kNativeParcelReadCount,
    {{Read<NativeParcelRead::I32>, Read<NativeParcelRead::I64>,
      Read<NativeParcelRead::Boolean>, Read<NativeParcelRead::String8>,
      Read<NativeParcelRead::String16>, Read<NativeParcelRead::String8Array>,
      Read<NativeParcelRead::String16Array>, Read<NativeParcelRead::IntArray>,
      Read<NativeParcelRead::LongArray>, Read<NativeParcelRead::ByteArray>,
      Read<NativeParcelRead::Bundle>, Read<NativeParcelRead::PlainCharSequence>,
      Read<NativeParcelRead::EmptyList>, Read<NativeParcelRead::NullableBoolean>,
      Read<NativeParcelRead::String16Set>, Read<NativeParcelRead::Rect>}}};

const char* StatusMessage(int32_t status) noexcept {
    switch (static_cast<NativeParcelStatus>(status)) {
    case NativeParcelStatus::StepLimit: return "native reader step limit exceeded";
    case NativeParcelStatus::UninitializedValue: return "read of uninitialized native register";
    case NativeParcelStatus::NumericObject: return "numeric native operation on an object";
    case NativeParcelStatus::InvalidLength: return "array length requested for null or lengthless object";
    case NativeParcelStatus::ObjectComparison: return "unsupported native object comparison";
    case NativeParcelStatus::InvalidAbi: return "native reader ABI mismatch";
    case NativeParcelStatus::InvalidBoolean: return "invalid boolean/presence marker";
    case NativeParcelStatus::ReadFailure: return "native Parcel transport failed";
    case NativeParcelStatus::Complete: return "";
    }
    return "unknown native reader status";
}

}  // namespace

NativeParcelResult RunNativeParcel(const MappedNativeParcelProgram& mapped,
                                  const AParcel* parcel,
                                  const parcel_wire::Limits& limits) noexcept {
    // Operational read failures are explicit values all the way through the
    // native callback ABI. An unexpected allocation/library exception is fatal;
    // no C++ exception may unwind through a generated code frame.
    NativeParcelResult result;
    const auto& program = mapped.program();
    if (!parcel || !mapped.entry() || limits.max_steps == 0 || limits.max_steps > 1024U * 1024U ||
        limits.max_array_elements > 65536 || limits.max_string_units > 16U * 1024U * 1024U ||
        limits.max_blob_bytes > 16U * 1024U * 1024U) {
        result.error = "invalid native reader entrypoint or execution limits";
        return result;
    }
    parcel_wire::Reader reader(parcel);
    const int32_t start = reader.position();
    const int32_t size = reader.size();
    if (start < 0 || size < start || size > 16 * 1024 * 1024) {
        result.error = "invalid or oversized input Parcel";
        return result;
    }
    std::vector<NativeParcelValue> values(program.register_count);
    ReadContext context{reader, limits, {}};
    NativeParcelFrame frame{values.data(), &context, program.register_count, 0, limits.max_steps, 0};
    const int32_t status = mapped.entry()(reader.native_handle(), &frame, &kApi);
    result.complete = status == static_cast<int32_t>(NativeParcelStatus::Complete);
    result.steps = frame.steps;
    result.consumed_bytes = reader.position() - start;
    result.has_bounds = context.has_bounds;
    result.bounds = context.bounds;
    result.registers.reserve(values.size());
    for (const auto& value : values) {
        result.registers.push_back({value.number, value.length,
            (value.flags & kNativeValueObject) != 0,
            (value.flags & kNativeValueInitialized) != 0});
    }
    if (!result.complete) {
        std::string field = Field(program, frame.instruction);
        result.error = context.error ? parcel_wire::DescribeError(*context.error) : StatusMessage(status);
        if (context.error) {
            int32_t field_start = context.field_start;
            if (context.error->element_index >= 0) {
                field += "[" + std::to_string(context.error->element_index) + "]";
                field_start = context.error->element_start;
            }
            result.error += " [field=" + field + " field_start=" + std::to_string(field_start) + "]";
        }
        if (frame.transport_status != STATUS_OK)
            result.error += " [transport_status=" + std::to_string(frame.transport_status) + "]";
        result.error += " [native_program=" + program.name + " instruction=" +
            std::to_string(frame.instruction) + " field=" + field +
            " at Parcel byte " + std::to_string(reader.position()) + "]";
    }
    return result;
}

}  // namespace execapp
