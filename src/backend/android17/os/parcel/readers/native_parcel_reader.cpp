#include "backend/android17/os/parcel/readers/native_parcel_reader.hpp"
#include "backend/android17/os/parcel/readers/ndk_parcel_reader.hpp"

#include <exception>

namespace backend::android17::os::detail {
namespace {

struct ReadContext {
    parcel_wire::Reader& reader;
    const NativeParcelProgram& program;
    const parcel_wire::Limits& limits;
    std::string error;
};

std::string Field(const NativeParcelProgram& program, uint32_t instruction) {
    if (instruction < program.fields.size() && !program.fields[instruction].empty())
        return program.fields[instruction];
    return program.name + ".instruction[" + std::to_string(instruction) + "]";
}

template <NativeParcelRead Operation>
int32_t Read(NativeParcelFrame* frame, uint32_t destination, uint32_t flags) noexcept {
    using namespace parcel_wire;
    if (!frame || !frame->reader || !frame->values || destination >= frame->register_count)
        return static_cast<int32_t>(NativeParcelStatus::InvalidAbi);
    auto& context = *static_cast<ReadContext*>(frame->reader);
    try {
        auto& reader = context.reader;
        const auto& limits = context.limits;
        const std::string field = Field(context.program, frame->instruction);
        reader.field(field);
        Value value;
        if constexpr (Operation == NativeParcelRead::I32) value = Number(Read32(reader));
        else if constexpr (Operation == NativeParcelRead::I64) value = Number(Read64(reader));
        else if constexpr (Operation == NativeParcelRead::Boolean) value = Number(Boolean(reader) ? 1 : 0);
        else if constexpr (Operation == NativeParcelRead::String8) value = String(reader, 1, limits);
        else if constexpr (Operation == NativeParcelRead::String16) value = String(reader, 2, limits);
        else if constexpr (Operation == NativeParcelRead::String8Array) value = Strings(reader, 1, limits, field, false);
        else if constexpr (Operation == NativeParcelRead::String16Array) value = Strings(reader, 2, limits, field, false);
        else if constexpr (Operation == NativeParcelRead::String16Set) value = Strings(reader, 2, limits, field, true);
        else if constexpr (Operation == NativeParcelRead::IntArray) value = PrimitiveArray(reader, 4, limits.max_array_elements);
        else if constexpr (Operation == NativeParcelRead::LongArray) value = PrimitiveArray(reader, 8, limits.max_array_elements);
        else if constexpr (Operation == NativeParcelRead::ByteArray) value = PrimitiveArray(reader, 1, limits.max_blob_bytes);
        else if constexpr (Operation == NativeParcelRead::Bundle) {
            if (flags & ~kNativeBundleHasIntent) reader.fail("unknown native Bundle flags");
            value = Bundle(reader, flags, limits);
        } else if constexpr (Operation == NativeParcelRead::PlainCharSequence) {
            if (Read32(reader) != 1) reader.fail("unsupported spanned CharSequence");
            value = String(reader, 1, limits);
        } else if constexpr (Operation == NativeParcelRead::EmptyList) {
            const int32_t count = Count(reader, limits.max_array_elements);
            if (count > 0) reader.fail("unsupported nonempty list");
            value = Object(count == 0, count);
        } else if constexpr (Operation == NativeParcelRead::NullableBoolean) {
            const int32_t raw = Read32(reader);
            if (raw < -1 || raw > 1) reader.fail("invalid nullable Boolean");
            value = Object(raw != -1);
        } else if constexpr (Operation == NativeParcelRead::Rect) {
            if (flags & ~kNativeCaptureRect) reader.fail("unknown native Rect flags");
            Rect rect;
            rect.left = Read32(reader); rect.top = Read32(reader);
            rect.right = Read32(reader); rect.bottom = Read32(reader);
            if (flags & kNativeCaptureRect) reader.captureRect(rect);
            value = Object(true);
        }
        frame->values[destination] = {
            value.number, value.length,
            kNativeValueInitialized | (value.is_object ? kNativeValueObject : 0U)};
        return static_cast<int32_t>(NativeParcelStatus::Complete);
    } catch (const std::exception& exception) {
        // Generated code has no C++ unwind metadata. Even failure-message
        // allocation must not let an exception escape through its stack.
        try { context.error = exception.what(); } catch (...) {}
        return static_cast<int32_t>(NativeParcelStatus::ReadFailure);
    } catch (...) {
        return static_cast<int32_t>(NativeParcelStatus::ReadFailure);
    }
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

const char* StatusMessage(int32_t status) {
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
                                  const parcel_wire::Limits& limits) {
    NativeParcelResult result;
    const auto& program = mapped.program();
    if (!parcel || !mapped.entry() || limits.max_steps == 0 || limits.max_steps > 1024U * 1024U ||
        limits.max_array_elements > 65536 || limits.max_string_units > 16U * 1024U * 1024U ||
        limits.max_blob_bytes > 16U * 1024U * 1024U) {
        result.error = "invalid native reader entrypoint or execution limits";
        return result;
    }
    const int32_t start = AParcel_getDataPosition(parcel);
    const int32_t size = AParcel_getDataSize(parcel);
    if (start < 0 || size < start || size > 16 * 1024 * 1024) {
        result.error = "invalid or oversized input Parcel";
        return result;
    }
    NdkParcelReader reader(parcel);
    std::vector<NativeParcelValue> values(program.register_count);
    ReadContext context{reader, program, limits, {}};
    NativeParcelFrame frame{values.data(), &context, program.register_count, 0, limits.max_steps, 0};
    const int32_t status = mapped.entry()(parcel, &frame, &kApi);
    result.complete = status == static_cast<int32_t>(NativeParcelStatus::Complete);
    result.steps = frame.steps;
    result.consumed_bytes = reader.position() - start;
    result.has_bounds = reader.has_bounds();
    result.bounds = reader.bounds();
    result.registers.reserve(values.size());
    for (const auto& value : values) {
        result.registers.push_back({value.number, value.length,
            (value.flags & kNativeValueObject) != 0,
            (value.flags & kNativeValueInitialized) != 0});
    }
    if (!result.complete) {
        result.error = context.error.empty() ? StatusMessage(status) : context.error;
        if (frame.transport_status != STATUS_OK)
            result.error += " [transport_status=" + std::to_string(frame.transport_status) + "]";
        result.error += " [native_program=" + program.name + " instruction=" +
            std::to_string(frame.instruction) + " field=" + Field(program, frame.instruction) +
            " at Parcel byte " + std::to_string(reader.position()) + "]";
    }
    return result;
}

}  // namespace backend::android17::os::detail
