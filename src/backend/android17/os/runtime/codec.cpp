#include <backend/android17/os/codec.hpp>

#include <backend/ndk/os/parcel.hpp>

#include <android/binder_ibinder.h>
#include <android/binder_status.h>

#include <algorithm>
#include <bit>
#include <concepts>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

constexpr std::int32_t null_size = -1;
constexpr std::uint8_t true_value = 1;
constexpr std::size_t word_bytes = sizeof(std::uint32_t);
constexpr std::size_t byte_bits = std::numeric_limits<std::uint8_t>::digits;
constexpr std::size_t terminator_bytes = 1;
constexpr std::size_t maximum_native_size = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());

struct FreeStorage {
    void operator()(void* storage) const noexcept { std::free(storage); }
};

struct BinderReference {
    AIBinder* value = nullptr;
    void release() noexcept { if (auto* previous = std::exchange(value, nullptr)) AIBinder_decStrong(previous); }
};

struct FileDescriptor {
    int value = -1;
    void release() noexcept { if (const int previous = std::exchange(value, -1); previous >= 0) (void)::close(previous); }
};

struct StatusDeleter {
    void operator()(AStatus* status) const noexcept { if (status) AStatus_delete(status); }
};

} // namespace

struct javaless_codec_call {
    AParcel* parcel = nullptr;
    backend::android17::os::CodecLimits limits;
    javaless_codec_status status = JAVALESS_CODEC_OK;
    std::uint32_t source_location = 0;
    std::uint32_t failure_location = 0;
    std::int32_t failure_position = -1;
    std::optional<core::semantic::ParcelError> parcel_error;
    std::int32_t exception_code = 0;
    std::int32_t service_specific_error = 0;
    std::int32_t native_status = 0;
    std::uint32_t depth = 0;
    std::uint32_t steps = 0;
    std::size_t allocated_bytes = 0;
    std::vector<std::unique_ptr<void, FreeStorage>> storage;
    std::vector<core::owned<BinderReference>> binders;
    std::vector<core::owned<FileDescriptor>> descriptors;
};

namespace {

void clear_values(javaless_codec_call& call) noexcept {
    call.storage.clear();
    call.binders.clear();
    call.descriptors.clear();
    call.allocated_bytes = 0;
}

[[nodiscard]] javaless_codec_status fail(javaless_codec_call* call, javaless_codec_status status) noexcept {
    if (!call) return JAVALESS_CODEC_INVALID_ARGUMENT;
    if (call->status != JAVALESS_CODEC_OK) return call->status;
    call->status = status == JAVALESS_CODEC_OK ? JAVALESS_CODEC_INVALID_ARGUMENT : status;
    call->failure_location = call->source_location;
    call->failure_position = call->parcel ? AParcel_getDataPosition(call->parcel) : -1;
    clear_values(*call);
    return call->status;
}

[[nodiscard]] javaless_codec_status check(javaless_codec_call* call) noexcept {
    if (!call) return JAVALESS_CODEC_INVALID_ARGUMENT;
    if (call->status != JAVALESS_CODEC_OK) return call->status;
    if (!call->parcel) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    if (call->steps >= call->limits.max_steps) return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
    ++call->steps;
    return JAVALESS_CODEC_OK;
}

[[nodiscard]] javaless_codec_status parcel_failure(javaless_codec_call* call, const core::semantic::ParcelError& error) noexcept {
    if (!call) return JAVALESS_CODEC_INVALID_ARGUMENT;
    if (call->status != JAVALESS_CODEC_OK) return call->status;
    call->parcel_error = error;
    call->native_status = error.native_status;
    const auto status = fail(call, JAVALESS_CODEC_PARCEL_ERROR);
    call->failure_position = error.position;
    return status;
}

[[nodiscard]] javaless_codec_status native_result(javaless_codec_call* call, binder_status_t status, const char* operation) noexcept {
    if (status == STATUS_OK) return JAVALESS_CODEC_OK;
    return parcel_failure(call, {core::semantic::ParcelErrorCode::native_failure(), status,
        call && call->parcel ? AParcel_getDataPosition(call->parcel) : -1, operation});
}

[[nodiscard]] std::size_t remaining_storage(const javaless_codec_call& call) noexcept {
    return call.limits.max_total_bytes - call.allocated_bytes;
}

[[nodiscard]] javaless_codec_status allocate_bytes(javaless_codec_call* call, std::uint64_t bytes, void** output) noexcept {
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    if (bytes == 0) { *output = nullptr; return JAVALESS_CODEC_OK; }
    if (bytes > remaining_storage(*call) || call->storage.size() >= call->limits.max_allocations)
        return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
    std::unique_ptr<void, FreeStorage> storage(std::calloc(1, static_cast<std::size_t>(bytes)));
    if (!storage) return fail(call, JAVALESS_CODEC_RESOURCE_EXHAUSTED);
    auto* pointer = storage.get();
    call->storage.push_back(std::move(storage));
    call->allocated_bytes += static_cast<std::size_t>(bytes);
    *output = pointer;
    return JAVALESS_CODEC_OK;
}

[[nodiscard]] javaless_codec_status valid_size(javaless_codec_call* call, std::int32_t count, const void* data, std::size_t maximum) noexcept {
    if (count < null_size || (count > 0 && !data) || (count == null_size && data))
        return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    if (count > 0 && static_cast<std::size_t>(count) > maximum)
        return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
    return JAVALESS_CODEC_OK;
}

template<class T>
concept ScalarValue = std::same_as<T, std::int32_t> || std::same_as<T, std::int64_t> ||
    std::same_as<T, bool> || std::same_as<T, float> || std::same_as<T, double>;

template<ScalarValue T, auto Read>
[[nodiscard]] javaless_codec_status read_scalar(javaless_codec_call* call, T* output) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    backend::ndk::os::ParcelReader reader(call->parcel);
    const auto result = (reader.*Read)();
    if (!result) return parcel_failure(call, result.error());
    *output = *result;
    return JAVALESS_CODEC_OK;
}

template<ScalarValue T, auto Write>
[[nodiscard]] javaless_codec_status write_scalar(javaless_codec_call* call, T value) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    backend::ndk::os::ParcelWriter writer(call->parcel);
    const auto result = (writer.*Write)(value);
    return result ? JAVALESS_CODEC_OK : parcel_failure(call, result.error());
}

template<class T>
concept ArrayElement = std::same_as<T, std::int8_t> || std::same_as<T, std::int32_t> ||
    std::same_as<T, std::int64_t> || std::same_as<T, float> || std::same_as<T, double>;

template<class T>
concept ArrayView = requires(T value) { value.data; value.size; };

template<ArrayElement T, ArrayView View, auto Read>
[[nodiscard]] javaless_codec_status read_array(javaless_codec_call* call, View* output) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    const auto maximum = std::min(call->limits.max_array_elements, remaining_storage(*call) / sizeof(T));
    backend::ndk::os::ParcelReader reader(call->parcel);
    const auto result = (reader.*Read)(maximum);
    if (!result) return parcel_failure(call, result.error());
    if (!*result) { *output = {nullptr, null_size}; return JAVALESS_CODEC_OK; }
    void* storage = nullptr;
    const auto bytes = (*result)->size() * sizeof(T);
    if (const auto status = allocate_bytes(call, bytes, &storage); status != JAVALESS_CODEC_OK) return status;
    if (bytes) std::memcpy(storage, (*result)->data(), bytes);
    *output = {static_cast<const T*>(storage), static_cast<std::int32_t>((*result)->size())};
    return JAVALESS_CODEC_OK;
}

template<ArrayElement T, ArrayView View, auto Write>
[[nodiscard]] javaless_codec_status write_array(javaless_codec_call* call, const View* input) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!input) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    if (const auto status = valid_size(call, input->size, input->data, call->limits.max_array_elements);
        status != JAVALESS_CODEC_OK) return status;
    if (input->size > 0 && static_cast<std::size_t>(input->size) > call->limits.max_total_bytes / sizeof(T))
        return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
    std::optional<std::span<const T>> view;
    if (input->size != null_size) view = std::span<const T>(input->data, static_cast<std::size_t>(input->size));
    backend::ndk::os::ParcelWriter writer(call->parcel);
    const auto result = (writer.*Write)(view, call->limits.max_array_elements);
    return result ? JAVALESS_CODEC_OK : parcel_failure(call, result.error());
}

[[nodiscard]] javaless_codec_status store_string(javaless_codec_call* call, const std::optional<std::string>& value, javaless_codec_string* output) noexcept {
    if (!value) { *output = {nullptr, null_size}; return JAVALESS_CODEC_OK; }
    if (value->empty()) { *output = {"", 0}; return JAVALESS_CODEC_OK; }
    void* storage = nullptr;
    if (const auto status = allocate_bytes(call, value->size() + 1, &storage); status != JAVALESS_CODEC_OK) return status;
    std::memcpy(storage, value->data(), value->size());
    *output = {static_cast<const char*>(storage), static_cast<std::int32_t>(value->size())};
    return JAVALESS_CODEC_OK;
}

[[nodiscard]] javaless_codec_status check_resources(javaless_codec_call* call) noexcept {
    if (call->binders.size() + call->descriptors.size() >= call->limits.max_resources)
        return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
    return JAVALESS_CODEC_OK;
}

} // namespace

namespace backend::android17::os {
namespace detail {

struct CodecAccess {
    [[nodiscard]] static constexpr CodecStatus status(javaless_codec_status value) noexcept { return CodecStatus(value); }
};

std::expected<void, CodecError> check_call_status(javaless_codec_call* call, javaless_codec_status status, std::string_view operation) noexcept {
    if (!call) return std::unexpected(CodecError{CodecStatus::invalid_argument(), operation});
    if (call->status != JAVALESS_CODEC_OK) status = call->status;
    if (status == JAVALESS_CODEC_OK) return {};
    (void)fail(call, status);
    return std::unexpected(CodecError{CodecAccess::status(call->status), operation,
        call->failure_location, call->failure_position, call->parcel_error,
        call->exception_code, call->service_specific_error, call->native_status});
}

} // namespace detail

std::expected<core::owned<CodecCall>, CodecError> CodecCall::create(AParcel* parcel, CodecLimits limits) noexcept {
    if (!parcel || limits.max_total_bytes == 0 || limits.max_total_bytes > maximum_native_size ||
        limits.max_string_bytes > limits.max_total_bytes || limits.max_array_elements > maximum_native_size ||
        limits.max_depth == 0 || limits.max_steps == 0 || limits.max_depth > limits.max_steps) {
        return std::unexpected(CodecError{CodecStatus::invalid_argument(), "create codec call"});
    }
    auto call = std::make_unique<javaless_codec_call>();
    call->parcel = parcel;
    call->limits = limits;
    return core::owned<CodecCall>::adopt(CodecCall(call.release()));
}

std::expected<void, CodecError> CodecCall::reset() const noexcept {
    return detail::check_call_status(call_, javaless_codec_v1_reset(call_), "reset codec call");
}

void CodecCall::release() noexcept {
    const std::unique_ptr<javaless_codec_call> owner(std::exchange(call_, nullptr));
}

} // namespace backend::android17::os

extern "C" {

javaless_codec_status javaless_codec_v1_reset(javaless_codec_call* call) noexcept {
    if (!call || !call->parcel) return JAVALESS_CODEC_INVALID_ARGUMENT;
    clear_values(*call);
    call->status = JAVALESS_CODEC_OK;
    call->source_location = 0;
    call->failure_location = 0;
    call->failure_position = -1;
    call->parcel_error.reset();
    call->exception_code = 0;
    call->service_specific_error = 0;
    call->native_status = 0;
    call->depth = 0;
    call->steps = 0;
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_status(const javaless_codec_call* call) noexcept {
    return call ? call->status : JAVALESS_CODEC_INVALID_ARGUMENT;
}

javaless_codec_status javaless_codec_v1_fail(javaless_codec_call* call, javaless_codec_status status, std::uint32_t location) noexcept {
    if (call && call->status == JAVALESS_CODEC_OK) call->source_location = location;
    return fail(call, status);
}

void javaless_codec_v1_location(javaless_codec_call* call, std::uint32_t location) noexcept {
    if (call && call->status == JAVALESS_CODEC_OK) call->source_location = location;
}

javaless_codec_status javaless_codec_v1_position(javaless_codec_call* call, std::int32_t* output) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    const auto position = AParcel_getDataPosition(call->parcel);
    if (position < 0 || position > AParcel_getDataSize(call->parcel)) return fail(call, JAVALESS_CODEC_INVALID_VALUE);
    *output = position;
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_seek(javaless_codec_call* call, std::int32_t position) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    const auto result = backend::ndk::os::ParcelWriter(call->parcel).set_position(position);
    return result ? JAVALESS_CODEC_OK : parcel_failure(call, result.error());
}

javaless_codec_status javaless_codec_v1_remaining(javaless_codec_call* call, std::int32_t* output) noexcept {
    std::int32_t position = 0;
    if (const auto status = javaless_codec_v1_position(call, &position); status != JAVALESS_CODEC_OK) return status;
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    *output = AParcel_getDataSize(call->parcel) - position;
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_enter(javaless_codec_call* call) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (call->depth >= call->limits.max_depth) return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
    ++call->depth;
    return JAVALESS_CODEC_OK;
}

void javaless_codec_v1_leave(javaless_codec_call* call) noexcept {
    if (!call || call->status != JAVALESS_CODEC_OK) return;
    if (call->depth) --call->depth;
    else (void)fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
}

javaless_codec_status javaless_codec_v1_step(javaless_codec_call* call) noexcept { return check(call); }

javaless_codec_status javaless_codec_v1_allocate(javaless_codec_call* call, std::uint64_t count, std::uint64_t size, std::uint32_t alignment, void** output) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!output || size == 0 || alignment == 0 || !std::has_single_bit(alignment) || alignment > alignof(std::max_align_t))
        return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    if (count > call->limits.max_array_elements || count > std::numeric_limits<std::uint64_t>::max() / size)
        return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
    return allocate_bytes(call, count * size, output);
}

javaless_codec_status javaless_codec_v1_check_count(javaless_codec_call* call, std::int32_t count, std::uint32_t size) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (count < null_size || size == 0) return fail(call, JAVALESS_CODEC_INVALID_VALUE);
    if (count <= 0) return JAVALESS_CODEC_OK;
    if (static_cast<std::size_t>(count) > call->limits.max_array_elements ||
        static_cast<std::uint64_t>(count) * size > call->limits.max_total_bytes)
        return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_read_i8(javaless_codec_call* call, std::int8_t* output) noexcept {
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    std::int32_t value = 0;
    if (const auto status = javaless_codec_v1_read_i32(call, &value); status != JAVALESS_CODEC_OK) return status;
    *output = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(value));
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_write_i8(javaless_codec_call* call, std::int8_t value) noexcept {
    return javaless_codec_v1_write_i32(call, value);
}

javaless_codec_status javaless_codec_v1_read_u16(javaless_codec_call* call, std::uint16_t* output) noexcept {
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    std::int32_t value = 0;
    if (const auto status = javaless_codec_v1_read_i32(call, &value); status != JAVALESS_CODEC_OK) return status;
    *output = static_cast<std::uint16_t>(value);
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_write_u16(javaless_codec_call* call, std::uint16_t value) noexcept {
    return javaless_codec_v1_write_i32(call, value);
}

javaless_codec_status javaless_codec_v1_read_i32(javaless_codec_call* call, std::int32_t* output) noexcept {
    return read_scalar<std::int32_t, &backend::ndk::os::ParcelReader::read_i32>(call, output);
}

javaless_codec_status javaless_codec_v1_write_i32(javaless_codec_call* call, std::int32_t value) noexcept {
    return write_scalar<std::int32_t, &backend::ndk::os::ParcelWriter::write_i32>(call, value);
}

javaless_codec_status javaless_codec_v1_read_i64(javaless_codec_call* call, std::int64_t* output) noexcept {
    return read_scalar<std::int64_t, &backend::ndk::os::ParcelReader::read_i64>(call, output);
}

javaless_codec_status javaless_codec_v1_write_i64(javaless_codec_call* call, std::int64_t value) noexcept {
    return write_scalar<std::int64_t, &backend::ndk::os::ParcelWriter::write_i64>(call, value);
}

javaless_codec_status javaless_codec_v1_read_f32(javaless_codec_call* call, float* output) noexcept {
    return read_scalar<float, &backend::ndk::os::ParcelReader::read_float>(call, output);
}

javaless_codec_status javaless_codec_v1_write_f32(javaless_codec_call* call, float value) noexcept {
    return write_scalar<float, &backend::ndk::os::ParcelWriter::write_float>(call, value);
}

javaless_codec_status javaless_codec_v1_read_f64(javaless_codec_call* call, double* output) noexcept {
    return read_scalar<double, &backend::ndk::os::ParcelReader::read_double>(call, output);
}

javaless_codec_status javaless_codec_v1_write_f64(javaless_codec_call* call, double value) noexcept {
    return write_scalar<double, &backend::ndk::os::ParcelWriter::write_double>(call, value);
}

javaless_codec_status javaless_codec_v1_read_i8_array(javaless_codec_call* call, javaless_codec_i8_array* output) noexcept {
    return read_array<std::int8_t, javaless_codec_i8_array, &backend::ndk::os::ParcelReader::read_byte_array>(call, output);
}

javaless_codec_status javaless_codec_v1_write_i8_array(javaless_codec_call* call, const javaless_codec_i8_array* input) noexcept {
    return write_array<std::int8_t, javaless_codec_i8_array, &backend::ndk::os::ParcelWriter::write_byte_array>(call, input);
}

javaless_codec_status javaless_codec_v1_read_i32_array(javaless_codec_call* call, javaless_codec_i32_array* output) noexcept {
    return read_array<std::int32_t, javaless_codec_i32_array, &backend::ndk::os::ParcelReader::read_i32_array>(call, output);
}

javaless_codec_status javaless_codec_v1_write_i32_array(javaless_codec_call* call, const javaless_codec_i32_array* input) noexcept {
    return write_array<std::int32_t, javaless_codec_i32_array, &backend::ndk::os::ParcelWriter::write_i32_array>(call, input);
}

javaless_codec_status javaless_codec_v1_read_i64_array(javaless_codec_call* call, javaless_codec_i64_array* output) noexcept {
    return read_array<std::int64_t, javaless_codec_i64_array, &backend::ndk::os::ParcelReader::read_i64_array>(call, output);
}

javaless_codec_status javaless_codec_v1_write_i64_array(javaless_codec_call* call, const javaless_codec_i64_array* input) noexcept {
    return write_array<std::int64_t, javaless_codec_i64_array, &backend::ndk::os::ParcelWriter::write_i64_array>(call, input);
}

javaless_codec_status javaless_codec_v1_read_f32_array(javaless_codec_call* call, javaless_codec_f32_array* output) noexcept {
    return read_array<float, javaless_codec_f32_array, &backend::ndk::os::ParcelReader::read_float_array>(call, output);
}

javaless_codec_status javaless_codec_v1_write_f32_array(javaless_codec_call* call, const javaless_codec_f32_array* input) noexcept {
    return write_array<float, javaless_codec_f32_array, &backend::ndk::os::ParcelWriter::write_float_array>(call, input);
}

javaless_codec_status javaless_codec_v1_read_f64_array(javaless_codec_call* call, javaless_codec_f64_array* output) noexcept {
    return read_array<double, javaless_codec_f64_array, &backend::ndk::os::ParcelReader::read_double_array>(call, output);
}

javaless_codec_status javaless_codec_v1_write_f64_array(javaless_codec_call* call, const javaless_codec_f64_array* input) noexcept {
    return write_array<double, javaless_codec_f64_array, &backend::ndk::os::ParcelWriter::write_double_array>(call, input);
}

javaless_codec_status javaless_codec_v1_read_bool(javaless_codec_call* call, std::uint8_t* output) noexcept {
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    bool value = false;
    const auto status = read_scalar<bool, &backend::ndk::os::ParcelReader::read_bool>(call, &value);
    if (status != JAVALESS_CODEC_OK) return status;
    *output = value ? true_value : 0;
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_write_bool(javaless_codec_call* call, std::uint8_t value) noexcept {
    if (value > true_value) return fail(call, JAVALESS_CODEC_INVALID_VALUE);
    return write_scalar<bool, &backend::ndk::os::ParcelWriter::write_bool>(call, value != 0);
}

javaless_codec_status javaless_codec_v1_read_string(javaless_codec_call* call, javaless_codec_string* output) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    const auto remaining = remaining_storage(*call);
    const auto maximum = std::min(call->limits.max_string_bytes, remaining ? remaining - 1 : 0);
    const auto result = backend::ndk::os::ParcelReader(call->parcel).read_string(maximum);
    if (!result) return parcel_failure(call, result.error());
    return store_string(call, *result, output);
}

javaless_codec_status javaless_codec_v1_write_string(javaless_codec_call* call, const javaless_codec_string* input) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!input) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    if (const auto status = valid_size(call, input->size, input->data, call->limits.max_string_bytes); status != JAVALESS_CODEC_OK) return status;
    std::optional<std::string_view> value;
    if (input->size != null_size) value = std::string_view(input->data ? input->data : "", static_cast<std::size_t>(input->size));
    const auto result = backend::ndk::os::ParcelWriter(call->parcel).write_string(value, call->limits.max_string_bytes);
    return result ? JAVALESS_CODEC_OK : parcel_failure(call, result.error());
}

javaless_codec_status javaless_codec_v1_copy_string(javaless_codec_call* call, const javaless_codec_string* input, javaless_codec_string* output) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!input || !output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    if (const auto status = valid_size(call, input->size, input->data, call->limits.max_string_bytes);
        status != JAVALESS_CODEC_OK) return status;
    if (input->size == null_size) { *output = {nullptr, null_size}; return JAVALESS_CODEC_OK; }
    if (input->size == 0) { *output = {"", 0}; return JAVALESS_CODEC_OK; }
    const auto size = static_cast<std::size_t>(input->size);
    void* storage = nullptr;
    if (const auto status = allocate_bytes(call, size + terminator_bytes, &storage); status != JAVALESS_CODEC_OK) return status;
    std::memcpy(storage, input->data, size);
    *output = {static_cast<const char*>(storage), static_cast<std::int32_t>(size)};
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_read_string8(javaless_codec_call* call, javaless_codec_string* output) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    backend::ndk::os::ParcelReader reader(call->parcel);
    const auto length = reader.read_i32();
    if (!length) return parcel_failure(call, length.error());
    if (*length == null_size) { *output = {nullptr, null_size}; return JAVALESS_CODEC_OK; }
    if (*length < 0) return fail(call, JAVALESS_CODEC_INVALID_VALUE);
    const auto size = static_cast<std::size_t>(*length);
    if (size > call->limits.max_string_bytes) return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
    const auto bytes = size + terminator_bytes;
    const auto padded = (bytes + word_bytes - 1) / word_bytes * word_bytes;
    if (padded > static_cast<std::size_t>(reader.size() - reader.position())) {
        return parcel_failure(call, {core::semantic::ParcelErrorCode::out_of_bounds(), STATUS_NOT_ENOUGH_DATA,
            reader.position(), "String8 payload exceeds Parcel"});
    }
    void* storage = nullptr;
    if (const auto status = allocate_bytes(call, bytes, &storage); status != JAVALESS_CODEC_OK) return status;
    auto* text = static_cast<char*>(storage);
    for (std::size_t offset = 0; offset < padded; offset += word_bytes) {
        const auto word = reader.read_i32();
        if (!word) return parcel_failure(call, word.error());
        const auto bits = static_cast<std::uint32_t>(*word);
        for (std::size_t byte = 0; byte < word_bytes && offset + byte < bytes; ++byte)
            text[offset + byte] = static_cast<char>(bits >> (byte * byte_bits));
    }
    if (text[size] != '\0') return fail(call, JAVALESS_CODEC_INVALID_VALUE);
    *output = {text, *length};
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_write_string8(javaless_codec_call* call, const javaless_codec_string* input) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!input) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    if (const auto status = valid_size(call, input->size, input->data, call->limits.max_string_bytes); status != JAVALESS_CODEC_OK) return status;
    backend::ndk::os::ParcelWriter writer(call->parcel);
    const auto count = writer.write_i32(input->size);
    if (!count) return parcel_failure(call, count.error());
    if (input->size == null_size) return JAVALESS_CODEC_OK;
    const auto size = static_cast<std::size_t>(input->size);
    const auto padded = (size + terminator_bytes + word_bytes - 1) / word_bytes * word_bytes;
    for (std::size_t offset = 0; offset < padded; offset += word_bytes) {
        std::uint32_t word = 0;
        for (std::size_t byte = 0; byte < word_bytes && offset + byte < size; ++byte)
            word |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(input->data[offset + byte])) << (byte * byte_bits);
        const auto result = writer.write_i32(std::bit_cast<std::int32_t>(word));
        if (!result) return parcel_failure(call, result.error());
    }
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_read_string_array(javaless_codec_call* call, javaless_codec_string_array* output) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    const auto remaining = remaining_storage(*call);
    const auto maximum = std::min(call->limits.max_array_elements, remaining / sizeof(javaless_codec_string));
    const auto result = backend::ndk::os::ParcelReader(call->parcel).read_string_array(
        maximum, std::min(call->limits.max_string_bytes, remaining), remaining);
    if (!result) return parcel_failure(call, result.error());
    if (!*result) { *output = {nullptr, null_size}; return JAVALESS_CODEC_OK; }
    void* storage = nullptr;
    if (const auto status = allocate_bytes(call, (*result)->size() * sizeof(javaless_codec_string), &storage); status != JAVALESS_CODEC_OK) return status;
    auto* values = static_cast<javaless_codec_string*>(storage);
    for (std::size_t index = 0; index < (*result)->size(); ++index) {
        if (const auto status = store_string(call, (**result)[index], &values[index]); status != JAVALESS_CODEC_OK) return status;
    }
    *output = {values, static_cast<std::int32_t>((*result)->size())};
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_write_string_array(javaless_codec_call* call, const javaless_codec_string_array* input) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!input) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    if (const auto status = valid_size(call, input->size, input->data, call->limits.max_array_elements); status != JAVALESS_CODEC_OK) return status;
    if (input->size > 0 && static_cast<std::size_t>(input->size) > call->limits.max_total_bytes / sizeof(std::optional<std::string_view>))
        return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
    std::vector<std::optional<std::string_view>> values;
    if (input->size > 0) values.reserve(static_cast<std::size_t>(input->size));
    std::size_t total = 0;
    for (std::int32_t index = 0; index < input->size; ++index) {
        const auto& value = input->data[index];
        if (const auto status = valid_size(call, value.size, value.data, call->limits.max_string_bytes); status != JAVALESS_CODEC_OK) return status;
        if (value.size == null_size) { values.emplace_back(std::nullopt); continue; }
        if (static_cast<std::size_t>(value.size) > call->limits.max_total_bytes - total) return fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED);
        total += static_cast<std::size_t>(value.size);
        values.emplace_back(std::string_view(value.data ? value.data : "", static_cast<std::size_t>(value.size)));
    }
    std::optional<std::span<const std::optional<std::string_view>>> view;
    if (input->size != null_size) view = values;
    const auto result = backend::ndk::os::ParcelWriter(call->parcel).write_string_array(view,
        call->limits.max_array_elements, call->limits.max_string_bytes, call->limits.max_total_bytes);
    return result ? JAVALESS_CODEC_OK : parcel_failure(call, result.error());
}

javaless_codec_status javaless_codec_v1_read_binder(javaless_codec_call* call, AIBinder** output) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    AIBinder* binder = nullptr;
    const auto native_status = AParcel_readStrongBinder(call->parcel, &binder);
    auto owner = core::owned<BinderReference>::adopt(BinderReference{binder});
    if (const auto status = native_result(call, native_status, "readStrongBinder"); status != JAVALESS_CODEC_OK) return status;
    if (binder) {
        if (const auto status = check_resources(call); status != JAVALESS_CODEC_OK) return status;
        call->binders.push_back(std::move(owner));
    }
    *output = binder;
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_write_binder(javaless_codec_call* call, AIBinder* binder) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    return native_result(call, AParcel_writeStrongBinder(call->parcel, binder), "writeStrongBinder");
}

javaless_codec_status javaless_codec_v1_read_parcel_fd(javaless_codec_call* call, std::int32_t* output) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!output) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    int descriptor = -1;
    const auto native_status = AParcel_readParcelFileDescriptor(call->parcel, &descriptor);
    auto owner = core::owned<FileDescriptor>::adopt(FileDescriptor{descriptor});
    if (const auto status = native_result(call, native_status, "readParcelFileDescriptor"); status != JAVALESS_CODEC_OK) return status;
    if (descriptor < -1) return fail(call, JAVALESS_CODEC_INVALID_VALUE);
    if (descriptor >= 0) {
        if (const auto status = check_resources(call); status != JAVALESS_CODEC_OK) return status;
        call->descriptors.push_back(std::move(owner));
    }
    *output = descriptor;
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_write_parcel_fd(javaless_codec_call* call, std::int32_t descriptor) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (descriptor < -1) return fail(call, JAVALESS_CODEC_INVALID_ARGUMENT);
    return native_result(call, AParcel_writeParcelFileDescriptor(call->parcel, descriptor), "writeParcelFileDescriptor");
}

javaless_codec_status javaless_codec_v1_read_status(javaless_codec_call* call) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    AStatus* raw = nullptr;
    const auto native_status = AParcel_readStatusHeader(call->parcel, &raw);
    const std::unique_ptr<AStatus, StatusDeleter> status(raw);
    if (const auto code = native_result(call, native_status, "readStatusHeader"); code != JAVALESS_CODEC_OK) return code;
    if (!status) return fail(call, JAVALESS_CODEC_INVALID_VALUE);
    if (AStatus_isOk(status.get())) return JAVALESS_CODEC_OK;
    call->exception_code = AStatus_getExceptionCode(status.get());
    call->service_specific_error = AStatus_getServiceSpecificError(status.get());
    call->native_status = AStatus_getStatus(status.get());
    return fail(call, JAVALESS_CODEC_REMOTE_EXCEPTION);
}

javaless_codec_status javaless_codec_v1_write_status(javaless_codec_call* call) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    const std::unique_ptr<AStatus, StatusDeleter> status(AStatus_newOk());
    if (!status) return fail(call, JAVALESS_CODEC_RESOURCE_EXHAUSTED);
    return native_result(call, AParcel_writeStatusHeader(call->parcel, status.get()), "writeStatusHeader");
}

} // extern "C"
