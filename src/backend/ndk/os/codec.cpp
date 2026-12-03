#include <backend/ndk/os/codec.hpp>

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

using NativeStatus = std::int32_t;
using backend::ndk::os::detail::CodecCallState;
constexpr NativeStatus status_ok = 0;
constexpr NativeStatus status_invalid_argument = -1;
constexpr NativeStatus status_parcel_error = -2;
constexpr NativeStatus status_limit_exceeded = -3;
constexpr NativeStatus status_invalid_value = -4;
constexpr NativeStatus status_remote_exception = -7;
constexpr NativeStatus status_resource_exhausted = -8;
struct StringView { const char* data; std::int32_t size; };
struct I8Array { const std::int8_t* data; std::int32_t size; };
struct I32Array { const std::int32_t* data; std::int32_t size; };
struct I64Array { const std::int64_t* data; std::int32_t size; };
struct F32Array { const float* data; std::int32_t size; };
struct F64Array { const double* data; std::int32_t size; };
NativeStatus native_read_i32(CodecCallState*, std::int32_t*) noexcept;
NativeStatus native_write_i32(CodecCallState*, std::int32_t) noexcept;


constexpr std::int32_t null_size = -1;
constexpr std::uint8_t true_value = 1;
constexpr std::size_t word_bytes = sizeof(std::uint32_t);
constexpr std::size_t byte_bits = std::numeric_limits<std::uint8_t>::digits;
constexpr std::size_t terminator_bytes = 1;
constexpr std::size_t maximum_native_size = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());

struct FreeStorage {
    void operator()(void* storage) const noexcept { std::free(storage); }
};

struct FileDescriptor {
    int value = -1;
    void release() noexcept { if (const int previous = std::exchange(value, -1); previous >= 0) (void)::close(previous); }
};

struct StatusDeleter {
    void operator()(AStatus* status) const noexcept { if (status) AStatus_delete(status); }
};

} // namespace

struct backend::ndk::os::detail::CodecCallState {
    AParcel* parcel = nullptr;
    backend::ndk::os::Codec::Limits limits;
    NativeStatus status = status_ok;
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
    std::vector<core::owned<backend::ndk::os::Codec::Binder>> binders;
    std::vector<core::owned<FileDescriptor>> descriptors;
};

namespace {

void clear_values(CodecCallState& call) noexcept {
    call.storage.clear();
    call.binders.clear();
    call.descriptors.clear();
    call.allocated_bytes = 0;
}

[[nodiscard]] NativeStatus fail(CodecCallState* call, NativeStatus status) noexcept {
    if (!call) return status_invalid_argument;
    if (call->status != status_ok) return call->status;
    call->status = status == status_ok ? status_invalid_argument : status;
    call->failure_location = call->source_location;
    call->failure_position = call->parcel ? AParcel_getDataPosition(call->parcel) : -1;
    clear_values(*call);
    return call->status;
}

[[nodiscard]] NativeStatus check(CodecCallState* call) noexcept {
    if (!call) return status_invalid_argument;
    if (call->status != status_ok) return call->status;
    if (!call->parcel) return fail(call, status_invalid_argument);
    if (call->steps >= call->limits.max_steps) return fail(call, status_limit_exceeded);
    ++call->steps;
    return status_ok;
}

[[nodiscard]] NativeStatus parcel_failure(CodecCallState* call, const core::semantic::ParcelError& error) noexcept {
    if (!call) return status_invalid_argument;
    if (call->status != status_ok) return call->status;
    call->parcel_error = error;
    call->native_status = error.native_status;
    const auto status = fail(call, status_parcel_error);
    call->failure_position = error.position;
    return status;
}

[[nodiscard]] NativeStatus native_result(CodecCallState* call, binder_status_t status, const char* operation) noexcept {
    if (status == STATUS_OK) return status_ok;
    return parcel_failure(call, {core::semantic::ParcelErrorCode::native_failure(), status,
        call && call->parcel ? AParcel_getDataPosition(call->parcel) : -1, operation});
}

[[nodiscard]] std::size_t remaining_storage(const CodecCallState& call) noexcept {
    return call.limits.max_total_bytes - call.allocated_bytes;
}

[[nodiscard]] NativeStatus allocate_bytes(CodecCallState* call, std::uint64_t bytes, void** output) noexcept {
    if (!output) return fail(call, status_invalid_argument);
    if (bytes == 0) { *output = nullptr; return status_ok; }
    if (bytes > remaining_storage(*call) || call->storage.size() >= call->limits.max_allocations)
        return fail(call, status_limit_exceeded);
    std::unique_ptr<void, FreeStorage> storage(std::calloc(1, static_cast<std::size_t>(bytes)));
    if (!storage) return fail(call, status_resource_exhausted);
    auto* pointer = storage.get();
    call->storage.push_back(std::move(storage));
    call->allocated_bytes += static_cast<std::size_t>(bytes);
    *output = pointer;
    return status_ok;
}

[[nodiscard]] NativeStatus valid_size(CodecCallState* call, std::int32_t count, const void* data, std::size_t maximum) noexcept {
    if (count < null_size || (count > 0 && !data) || (count == null_size && data))
        return fail(call, status_invalid_argument);
    if (count > 0 && static_cast<std::size_t>(count) > maximum)
        return fail(call, status_limit_exceeded);
    return status_ok;
}

template<class T>
concept ScalarValue = std::same_as<T, std::int32_t> || std::same_as<T, std::int64_t> ||
    std::same_as<T, bool> || std::same_as<T, float> || std::same_as<T, double>;

template<ScalarValue T, auto Read>
[[nodiscard]] NativeStatus read_scalar(CodecCallState* call, T* output) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!output) return fail(call, status_invalid_argument);
    backend::ndk::os::ParcelReader reader(call->parcel);
    const auto result = (reader.*Read)();
    if (!result) return parcel_failure(call, result.error());
    *output = *result;
    return status_ok;
}

template<ScalarValue T, auto Write>
[[nodiscard]] NativeStatus write_scalar(CodecCallState* call, T value) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    backend::ndk::os::ParcelWriter writer(call->parcel);
    const auto result = (writer.*Write)(value);
    return result ? status_ok : parcel_failure(call, result.error());
}

template<class T>
concept ArrayElement = std::same_as<T, std::int8_t> || std::same_as<T, std::int32_t> ||
    std::same_as<T, std::int64_t> || std::same_as<T, float> || std::same_as<T, double>;

template<class T>
concept ArrayView = requires(T value) { value.data; value.size; };

template<ArrayElement T, ArrayView View, auto Read>
[[nodiscard]] NativeStatus read_array(CodecCallState* call, View* output) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!output) return fail(call, status_invalid_argument);
    const auto maximum = std::min(call->limits.max_array_elements, remaining_storage(*call) / sizeof(T));
    backend::ndk::os::ParcelReader reader(call->parcel);
    const auto result = (reader.*Read)(maximum);
    if (!result) return parcel_failure(call, result.error());
    if (!*result) { *output = {nullptr, null_size}; return status_ok; }
    void* storage = nullptr;
    const auto bytes = (*result)->size() * sizeof(T);
    if (const auto status = allocate_bytes(call, bytes, &storage); status != status_ok) return status;
    if (bytes) std::memcpy(storage, (*result)->data(), bytes);
    *output = {static_cast<const T*>(storage), static_cast<std::int32_t>((*result)->size())};
    return status_ok;
}

template<ArrayElement T, ArrayView View, auto Write>
[[nodiscard]] NativeStatus write_array(CodecCallState* call, const View* input) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!input) return fail(call, status_invalid_argument);
    if (const auto status = valid_size(call, input->size, input->data, call->limits.max_array_elements);
        status != status_ok) return status;
    if (input->size > 0 && static_cast<std::size_t>(input->size) > call->limits.max_total_bytes / sizeof(T))
        return fail(call, status_limit_exceeded);
    std::optional<std::span<const T>> view;
    if (input->size != null_size) view = std::span<const T>(input->data, static_cast<std::size_t>(input->size));
    backend::ndk::os::ParcelWriter writer(call->parcel);
    const auto result = (writer.*Write)(view, call->limits.max_array_elements);
    return result ? status_ok : parcel_failure(call, result.error());
}

[[nodiscard]] NativeStatus store_string(CodecCallState* call, const std::optional<std::string>& value, StringView* output) noexcept {
    if (!value) { *output = {nullptr, null_size}; return status_ok; }
    if (value->empty()) { *output = {"", 0}; return status_ok; }
    void* storage = nullptr;
    if (const auto status = allocate_bytes(call, value->size() + 1, &storage); status != status_ok) return status;
    std::memcpy(storage, value->data(), value->size());
    *output = {static_cast<const char*>(storage), static_cast<std::int32_t>(value->size())};
    return status_ok;
}

[[nodiscard]] NativeStatus check_resources(CodecCallState* call) noexcept {
    if (call->binders.size() + call->descriptors.size() >= call->limits.max_resources)
        return fail(call, status_limit_exceeded);
    return status_ok;
}

} // namespace

namespace {

NativeStatus native_reset(CodecCallState* call) noexcept {
    if (!call || !call->parcel) return status_invalid_argument;
    clear_values(*call);
    call->status = status_ok;
    call->source_location = 0;
    call->failure_location = 0;
    call->failure_position = -1;
    call->parcel_error.reset();
    call->exception_code = 0;
    call->service_specific_error = 0;
    call->native_status = 0;
    call->depth = 0;
    call->steps = 0;
    return status_ok;
}

NativeStatus native_status(const CodecCallState* call) noexcept {
    return call ? call->status : status_invalid_argument;
}

NativeStatus native_fail(CodecCallState* call, NativeStatus status, std::uint32_t location) noexcept {
    if (call && call->status == status_ok) call->source_location = location;
    return fail(call, status);
}

void native_location(CodecCallState* call, std::uint32_t location) noexcept {
    if (call && call->status == status_ok) call->source_location = location;
}

NativeStatus native_position(CodecCallState* call, std::int32_t* output) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!output) return fail(call, status_invalid_argument);
    const auto position = AParcel_getDataPosition(call->parcel);
    if (position < 0 || position > AParcel_getDataSize(call->parcel)) return fail(call, status_invalid_value);
    *output = position;
    return status_ok;
}

NativeStatus native_seek(CodecCallState* call, std::int32_t position) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    const auto result = backend::ndk::os::ParcelWriter(call->parcel).set_position(position);
    return result ? status_ok : parcel_failure(call, result.error());
}

NativeStatus native_remaining(CodecCallState* call, std::int32_t* output) noexcept {
    std::int32_t position = 0;
    if (const auto status = native_position(call, &position); status != status_ok) return status;
    if (!output) return fail(call, status_invalid_argument);
    *output = AParcel_getDataSize(call->parcel) - position;
    return status_ok;
}

NativeStatus native_enter(CodecCallState* call) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (call->depth >= call->limits.max_depth) return fail(call, status_limit_exceeded);
    ++call->depth;
    return status_ok;
}

void native_leave(CodecCallState* call) noexcept {
    if (!call || call->status != status_ok) return;
    if (call->depth) --call->depth;
    else (void)fail(call, status_invalid_argument);
}

NativeStatus native_step(CodecCallState* call) noexcept { return check(call); }

NativeStatus native_allocate(CodecCallState* call, std::uint64_t count, std::uint64_t size, std::uint32_t alignment, void** output) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!output || size == 0 || alignment == 0 || !std::has_single_bit(alignment) || alignment > alignof(std::max_align_t))
        return fail(call, status_invalid_argument);
    if (count > call->limits.max_array_elements || count > std::numeric_limits<std::uint64_t>::max() / size)
        return fail(call, status_limit_exceeded);
    return allocate_bytes(call, count * size, output);
}

NativeStatus native_check_count(CodecCallState* call, std::int32_t count, std::uint32_t size) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (count < null_size || size == 0) return fail(call, status_invalid_value);
    if (count <= 0) return status_ok;
    if (static_cast<std::size_t>(count) > call->limits.max_array_elements ||
        static_cast<std::uint64_t>(count) * size > call->limits.max_total_bytes)
        return fail(call, status_limit_exceeded);
    return status_ok;
}

NativeStatus native_read_i8(CodecCallState* call, std::int8_t* output) noexcept {
    if (!output) return fail(call, status_invalid_argument);
    std::int32_t value = 0;
    if (const auto status = native_read_i32(call, &value); status != status_ok) return status;
    *output = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(value));
    return status_ok;
}

NativeStatus native_write_i8(CodecCallState* call, std::int8_t value) noexcept {
    return native_write_i32(call, value);
}

NativeStatus native_read_u16(CodecCallState* call, std::uint16_t* output) noexcept {
    if (!output) return fail(call, status_invalid_argument);
    std::int32_t value = 0;
    if (const auto status = native_read_i32(call, &value); status != status_ok) return status;
    *output = static_cast<std::uint16_t>(value);
    return status_ok;
}

NativeStatus native_write_u16(CodecCallState* call, std::uint16_t value) noexcept {
    return native_write_i32(call, value);
}

NativeStatus native_read_i32(CodecCallState* call, std::int32_t* output) noexcept {
    return read_scalar<std::int32_t, &backend::ndk::os::ParcelReader::read_i32>(call, output);
}

NativeStatus native_write_i32(CodecCallState* call, std::int32_t value) noexcept {
    return write_scalar<std::int32_t, &backend::ndk::os::ParcelWriter::write_i32>(call, value);
}

NativeStatus native_read_i64(CodecCallState* call, std::int64_t* output) noexcept {
    return read_scalar<std::int64_t, &backend::ndk::os::ParcelReader::read_i64>(call, output);
}

NativeStatus native_write_i64(CodecCallState* call, std::int64_t value) noexcept {
    return write_scalar<std::int64_t, &backend::ndk::os::ParcelWriter::write_i64>(call, value);
}

NativeStatus native_read_f32(CodecCallState* call, float* output) noexcept {
    return read_scalar<float, &backend::ndk::os::ParcelReader::read_float>(call, output);
}

NativeStatus native_write_f32(CodecCallState* call, float value) noexcept {
    return write_scalar<float, &backend::ndk::os::ParcelWriter::write_float>(call, value);
}

NativeStatus native_read_f64(CodecCallState* call, double* output) noexcept {
    return read_scalar<double, &backend::ndk::os::ParcelReader::read_double>(call, output);
}

NativeStatus native_write_f64(CodecCallState* call, double value) noexcept {
    return write_scalar<double, &backend::ndk::os::ParcelWriter::write_double>(call, value);
}

NativeStatus native_read_i8_array(CodecCallState* call, I8Array* output) noexcept {
    return read_array<std::int8_t, I8Array, &backend::ndk::os::ParcelReader::read_byte_array>(call, output);
}

NativeStatus native_write_i8_array(CodecCallState* call, const I8Array* input) noexcept {
    return write_array<std::int8_t, I8Array, &backend::ndk::os::ParcelWriter::write_byte_array>(call, input);
}

NativeStatus native_read_i32_array(CodecCallState* call, I32Array* output) noexcept {
    return read_array<std::int32_t, I32Array, &backend::ndk::os::ParcelReader::read_i32_array>(call, output);
}

NativeStatus native_write_i32_array(CodecCallState* call, const I32Array* input) noexcept {
    return write_array<std::int32_t, I32Array, &backend::ndk::os::ParcelWriter::write_i32_array>(call, input);
}

NativeStatus native_read_i64_array(CodecCallState* call, I64Array* output) noexcept {
    return read_array<std::int64_t, I64Array, &backend::ndk::os::ParcelReader::read_i64_array>(call, output);
}

NativeStatus native_write_i64_array(CodecCallState* call, const I64Array* input) noexcept {
    return write_array<std::int64_t, I64Array, &backend::ndk::os::ParcelWriter::write_i64_array>(call, input);
}

NativeStatus native_read_f32_array(CodecCallState* call, F32Array* output) noexcept {
    return read_array<float, F32Array, &backend::ndk::os::ParcelReader::read_float_array>(call, output);
}

NativeStatus native_write_f32_array(CodecCallState* call, const F32Array* input) noexcept {
    return write_array<float, F32Array, &backend::ndk::os::ParcelWriter::write_float_array>(call, input);
}

NativeStatus native_read_f64_array(CodecCallState* call, F64Array* output) noexcept {
    return read_array<double, F64Array, &backend::ndk::os::ParcelReader::read_double_array>(call, output);
}

NativeStatus native_write_f64_array(CodecCallState* call, const F64Array* input) noexcept {
    return write_array<double, F64Array, &backend::ndk::os::ParcelWriter::write_double_array>(call, input);
}

NativeStatus native_read_bool(CodecCallState* call, std::uint8_t* output) noexcept {
    if (!output) return fail(call, status_invalid_argument);
    bool value = false;
    const auto status = read_scalar<bool, &backend::ndk::os::ParcelReader::read_bool>(call, &value);
    if (status != status_ok) return status;
    *output = value ? true_value : 0;
    return status_ok;
}

NativeStatus native_write_bool(CodecCallState* call, std::uint8_t value) noexcept {
    if (value > true_value) return fail(call, status_invalid_value);
    return write_scalar<bool, &backend::ndk::os::ParcelWriter::write_bool>(call, value != 0);
}

NativeStatus native_read_string(CodecCallState* call, StringView* output) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!output) return fail(call, status_invalid_argument);
    const auto remaining = remaining_storage(*call);
    const auto maximum = std::min(call->limits.max_string_bytes, remaining ? remaining - 1 : 0);
    const auto result = backend::ndk::os::ParcelReader(call->parcel).read_string(maximum);
    if (!result) return parcel_failure(call, result.error());
    return store_string(call, *result, output);
}

NativeStatus native_write_string(CodecCallState* call, const StringView* input) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!input) return fail(call, status_invalid_argument);
    if (const auto status = valid_size(call, input->size, input->data, call->limits.max_string_bytes); status != status_ok) return status;
    std::optional<std::string_view> value;
    if (input->size != null_size) value = std::string_view(input->data ? input->data : "", static_cast<std::size_t>(input->size));
    const auto result = backend::ndk::os::ParcelWriter(call->parcel).write_string(value, call->limits.max_string_bytes);
    return result ? status_ok : parcel_failure(call, result.error());
}

NativeStatus native_copy_string(CodecCallState* call, const StringView* input, StringView* output) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!input || !output) return fail(call, status_invalid_argument);
    if (const auto status = valid_size(call, input->size, input->data, call->limits.max_string_bytes);
        status != status_ok) return status;
    if (input->size == null_size) { *output = {nullptr, null_size}; return status_ok; }
    if (input->size == 0) { *output = {"", 0}; return status_ok; }
    const auto size = static_cast<std::size_t>(input->size);
    void* storage = nullptr;
    if (const auto status = allocate_bytes(call, size + terminator_bytes, &storage); status != status_ok) return status;
    std::memcpy(storage, input->data, size);
    *output = {static_cast<const char*>(storage), static_cast<std::int32_t>(size)};
    return status_ok;
}

NativeStatus native_read_string8(CodecCallState* call, StringView* output) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!output) return fail(call, status_invalid_argument);
    backend::ndk::os::ParcelReader reader(call->parcel);
    const auto length = reader.read_i32();
    if (!length) return parcel_failure(call, length.error());
    if (*length == null_size) { *output = {nullptr, null_size}; return status_ok; }
    if (*length < 0) return fail(call, status_invalid_value);
    const auto size = static_cast<std::size_t>(*length);
    if (size > call->limits.max_string_bytes) return fail(call, status_limit_exceeded);
    const auto bytes = size + terminator_bytes;
    const auto padded = (bytes + word_bytes - 1) / word_bytes * word_bytes;
    if (padded > static_cast<std::size_t>(reader.size() - reader.position())) {
        return parcel_failure(call, {core::semantic::ParcelErrorCode::out_of_bounds(), STATUS_NOT_ENOUGH_DATA,
            reader.position(), "String8 payload exceeds Parcel"});
    }
    void* storage = nullptr;
    if (const auto status = allocate_bytes(call, bytes, &storage); status != status_ok) return status;
    auto* text = static_cast<char*>(storage);
    for (std::size_t offset = 0; offset < padded; offset += word_bytes) {
        const auto word = reader.read_i32();
        if (!word) return parcel_failure(call, word.error());
        const auto bits = static_cast<std::uint32_t>(*word);
        for (std::size_t byte = 0; byte < word_bytes && offset + byte < bytes; ++byte)
            text[offset + byte] = static_cast<char>(bits >> (byte * byte_bits));
    }
    if (text[size] != '\0') return fail(call, status_invalid_value);
    *output = {text, *length};
    return status_ok;
}

NativeStatus native_write_string8(CodecCallState* call, const StringView* input) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!input) return fail(call, status_invalid_argument);
    if (const auto status = valid_size(call, input->size, input->data, call->limits.max_string_bytes); status != status_ok) return status;
    backend::ndk::os::ParcelWriter writer(call->parcel);
    const auto count = writer.write_i32(input->size);
    if (!count) return parcel_failure(call, count.error());
    if (input->size == null_size) return status_ok;
    const auto size = static_cast<std::size_t>(input->size);
    const auto padded = (size + terminator_bytes + word_bytes - 1) / word_bytes * word_bytes;
    for (std::size_t offset = 0; offset < padded; offset += word_bytes) {
        std::uint32_t word = 0;
        for (std::size_t byte = 0; byte < word_bytes && offset + byte < size; ++byte)
            word |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(input->data[offset + byte])) << (byte * byte_bits);
        const auto result = writer.write_i32(std::bit_cast<std::int32_t>(word));
        if (!result) return parcel_failure(call, result.error());
    }
    return status_ok;
}

NativeStatus native_read_binder(CodecCallState* call, AIBinder** output) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!output) return fail(call, status_invalid_argument);
    AIBinder* binder = nullptr;
    const auto native_status = AParcel_readStrongBinder(call->parcel, &binder);
    auto owner = core::owned<backend::ndk::os::Codec::Binder>::adopt(backend::ndk::os::Codec::Binder::borrow(binder));
    if (const auto status = native_result(call, native_status, "readStrongBinder"); status != status_ok) return status;
    if (binder) {
        if (const auto status = check_resources(call); status != status_ok) return status;
        call->binders.push_back(std::move(owner));
    }
    *output = binder;
    return status_ok;
}

NativeStatus native_write_binder(CodecCallState* call, AIBinder* binder) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    return native_result(call, AParcel_writeStrongBinder(call->parcel, binder), "writeStrongBinder");
}

NativeStatus native_read_parcel_fd(CodecCallState* call, std::int32_t* output) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (!output) return fail(call, status_invalid_argument);
    int descriptor = -1;
    const auto native_status = AParcel_readParcelFileDescriptor(call->parcel, &descriptor);
    auto owner = core::owned<FileDescriptor>::adopt(FileDescriptor{descriptor});
    if (const auto status = native_result(call, native_status, "readParcelFileDescriptor"); status != status_ok) return status;
    if (descriptor < -1) return fail(call, status_invalid_value);
    if (descriptor >= 0) {
        if (const auto status = check_resources(call); status != status_ok) return status;
        call->descriptors.push_back(std::move(owner));
    }
    *output = descriptor;
    return status_ok;
}

NativeStatus native_write_parcel_fd(CodecCallState* call, std::int32_t descriptor) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    if (descriptor < -1) return fail(call, status_invalid_argument);
    return native_result(call, AParcel_writeParcelFileDescriptor(call->parcel, descriptor), "writeParcelFileDescriptor");
}

NativeStatus native_read_status(CodecCallState* call) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    AStatus* raw = nullptr;
    const auto native_status = AParcel_readStatusHeader(call->parcel, &raw);
    const std::unique_ptr<AStatus, StatusDeleter> status(raw);
    if (const auto code = native_result(call, native_status, "readStatusHeader"); code != status_ok) return code;
    if (!status) return fail(call, status_invalid_value);
    if (AStatus_isOk(status.get())) return status_ok;
    call->exception_code = AStatus_getExceptionCode(status.get());
    call->service_specific_error = AStatus_getServiceSpecificError(status.get());
    call->native_status = AStatus_getStatus(status.get());
    return fail(call, status_remote_exception);
}

NativeStatus native_write_status(CodecCallState* call) noexcept {
    if (const auto status = check(call); status != status_ok) return status;
    const std::unique_ptr<AStatus, StatusDeleter> status(AStatus_newOk());
    if (!status) return fail(call, status_resource_exhausted);
    return native_result(call, AParcel_writeStatusHeader(call->parcel, status.get()), "writeStatusHeader");
}

} // namespace

namespace backend::ndk::os {

void Codec::Binder::release() noexcept {
    if (auto* previous = std::exchange(binder_, nullptr)) AIBinder_decStrong(previous);
}

std::expected<void, Codec::Error> Codec::Call::checked(std::int32_t status, std::string_view operation) const noexcept {
    if (!call_) return std::unexpected(Error{Status::invalid_argument(), operation});
    if (call_->status != status_ok) status = call_->status;
    if (status == status_ok) return {};
    // Operation names are local static literals; generated semantic names are
    // captured separately by the frontend ABI before it executes an entry.
    (void)::fail(call_, status);
    return std::unexpected(Error{Status{call_->status}, operation, call_->failure_location,
        call_->failure_position, call_->parcel_error, call_->exception_code,
        call_->service_specific_error, call_->native_status});
}

std::expected<core::owned<Codec::Call>, Codec::Error> Codec::Call::create(Parcel parcel, Limits limits) noexcept {
    if (!parcel.native_handle() || limits.max_total_bytes > maximum_native_size ||
        limits.max_string_bytes > maximum_native_size || limits.max_array_elements > maximum_native_size)
        return std::unexpected(Error{Status::invalid_argument(), "create codec call"});
    auto call = std::make_unique<detail::CodecCallState>();
    call->parcel = parcel.native_handle();
    call->limits = limits;
    return core::owned<Call>::adopt(Call{call.release()});
}

Codec::Limits Codec::Call::limits() const noexcept { return call_ ? call_->limits : Limits{}; }

std::expected<void, Codec::Error> Codec::Call::reset() const noexcept {
    return checked(native_reset(call_), "reset codec call");
}
std::expected<void, Codec::Error> Codec::Call::result(std::string_view operation) const noexcept {
    return checked(native_status(call_), operation);
}
std::expected<void, Codec::Error> Codec::Call::fail(Status status, std::uint32_t location,
        std::int32_t native_detail) const noexcept {
    if (call_ && call_->status == status_ok) call_->native_status = native_detail;
    return checked(native_fail(call_, status.value_, location), "fail codec call");
}
void Codec::Call::location(std::uint32_t value) const noexcept { native_location(call_, value); }
void Codec::Call::release() noexcept {
    const std::unique_ptr<detail::CodecCallState> owner(std::exchange(call_, nullptr));
}
std::expected<std::int32_t, Codec::Error> Codec::Call::position() const noexcept {
    std::int32_t value{};
    auto result = checked(native_position(call_, &value), "position");
    if (!result) return std::unexpected(std::move(result.error()));
    return value;
}
std::expected<std::int32_t, Codec::Error> Codec::Call::remaining() const noexcept {
    std::int32_t value{};
    auto result = checked(native_remaining(call_, &value), "remaining");
    if (!result) return std::unexpected(std::move(result.error()));
    return value;
}
std::expected<std::int8_t, Codec::Error> Codec::Call::read_i8() const noexcept {
    std::int8_t value{};
    auto result = checked(native_read_i8(call_, &value), "read i8");
    if (!result) return std::unexpected(std::move(result.error()));
    return value;
}
std::expected<std::uint16_t, Codec::Error> Codec::Call::read_u16() const noexcept {
    std::uint16_t value{};
    auto result = checked(native_read_u16(call_, &value), "read u16");
    if (!result) return std::unexpected(std::move(result.error()));
    return value;
}
std::expected<std::int32_t, Codec::Error> Codec::Call::read_i32() const noexcept {
    std::int32_t value{};
    auto result = checked(native_read_i32(call_, &value), "read i32");
    if (!result) return std::unexpected(std::move(result.error()));
    return value;
}
std::expected<std::int64_t, Codec::Error> Codec::Call::read_i64() const noexcept {
    std::int64_t value{};
    auto result = checked(native_read_i64(call_, &value), "read i64");
    if (!result) return std::unexpected(std::move(result.error()));
    return value;
}
std::expected<bool, Codec::Error> Codec::Call::read_bool() const noexcept {
    std::uint8_t value{};
    auto result = checked(native_read_bool(call_, &value), "read bool");
    if (!result) return std::unexpected(std::move(result.error()));
    return value != 0;
}
std::expected<float, Codec::Error> Codec::Call::read_f32() const noexcept {
    float value{};
    auto result = checked(native_read_f32(call_, &value), "read f32");
    if (!result) return std::unexpected(std::move(result.error()));
    return value;
}
std::expected<double, Codec::Error> Codec::Call::read_f64() const noexcept {
    double value{};
    auto result = checked(native_read_f64(call_, &value), "read f64");
    if (!result) return std::unexpected(std::move(result.error()));
    return value;
}
std::expected<std::int32_t, Codec::Error> Codec::Call::read_parcel_fd() const noexcept {
    std::int32_t value{};
    auto result = checked(native_read_parcel_fd(call_, &value), "read parcel fd");
    if (!result) return std::unexpected(std::move(result.error()));
    return value;
}
std::expected<void, Codec::Error> Codec::Call::seek(std::int32_t value) const noexcept {
    return checked(native_seek(call_, value), "seek");
}
std::expected<void, Codec::Error> Codec::Call::write_i8(std::int8_t value) const noexcept {
    return checked(native_write_i8(call_, value), "write i8");
}
std::expected<void, Codec::Error> Codec::Call::write_u16(std::uint16_t value) const noexcept {
    return checked(native_write_u16(call_, value), "write u16");
}
std::expected<void, Codec::Error> Codec::Call::write_i32(std::int32_t value) const noexcept {
    return checked(native_write_i32(call_, value), "write i32");
}
std::expected<void, Codec::Error> Codec::Call::write_i64(std::int64_t value) const noexcept {
    return checked(native_write_i64(call_, value), "write i64");
}
std::expected<void, Codec::Error> Codec::Call::write_bool(bool value) const noexcept {
    return checked(native_write_bool(call_, value ? 1 : 0), "write bool");
}
std::expected<void, Codec::Error> Codec::Call::write_f32(float value) const noexcept {
    return checked(native_write_f32(call_, value), "write f32");
}
std::expected<void, Codec::Error> Codec::Call::write_f64(double value) const noexcept {
    return checked(native_write_f64(call_, value), "write f64");
}
std::expected<void, Codec::Error> Codec::Call::write_parcel_fd(std::int32_t value) const noexcept {
    return checked(native_write_parcel_fd(call_, value), "write parcel fd");
}
std::expected<void, Codec::Error> Codec::Call::enter() const noexcept {
    return checked(native_enter(call_), "enter");
}
std::expected<void, Codec::Error> Codec::Call::step() const noexcept {
    return checked(native_step(call_), "step");
}
std::expected<void, Codec::Error> Codec::Call::read_status() const noexcept {
    return checked(native_read_status(call_), "read status");
}
std::expected<void, Codec::Error> Codec::Call::write_status() const noexcept {
    return checked(native_write_status(call_), "write status");
}
std::expected<void, Codec::Error> Codec::Call::leave() const noexcept {
    native_leave(call_);
    return result("leave");
}
std::expected<void*, Codec::Error> Codec::Call::allocate(std::uint64_t count, std::uint64_t size,
        std::uint32_t alignment) const noexcept {
    void* value = nullptr;
    auto result = checked(native_allocate(call_, count, size, alignment, &value), "allocate");
    if (!result) return std::unexpected(std::move(result.error()));
    return value;
}
std::expected<void, Codec::Error> Codec::Call::check_count(std::int32_t count, std::uint32_t size) const noexcept {
    return checked(native_check_count(call_, count, size), "check count");
}
std::expected<void*, Codec::Error> Codec::Call::retain(std::size_t bytes, std::uint32_t alignment) const noexcept {
    if (auto ready = checked(check(call_), "retain codec value"); !ready)
        return std::unexpected(std::move(ready.error()));
    if (alignment == 0 || !std::has_single_bit(alignment) || alignment > alignof(std::max_align_t)) {
        auto rejected = fail(Status::invalid_argument(), 0, 0);
        return std::unexpected(std::move(rejected.error()));
    }
    void* value = nullptr;
    auto retained = checked(allocate_bytes(call_, bytes, &value), "retain codec value");
    if (!retained) return std::unexpected(std::move(retained.error()));
    return value;
}
std::expected<std::optional<std::string_view>, Codec::Error> Codec::Call::read_string() const noexcept {
    StringView value{};
    auto result = checked(native_read_string(call_, &value), "read string");
    if (!result) return std::unexpected(std::move(result.error()));
    if (value.size < 0) return std::nullopt;
    return std::string_view{value.data ? value.data : "", static_cast<std::size_t>(value.size)};
}
std::expected<void, Codec::Error> Codec::Call::write_string(std::optional<std::string_view> value) const noexcept {
    if (value && value->size() > maximum_native_size) return fail(Status::limit_exceeded(), 0, 0);
    const StringView input{value ? value->data() : nullptr, value ? static_cast<std::int32_t>(value->size()) : -1};
    return checked(native_write_string(call_, &input), "write string");
}
std::expected<std::optional<std::string_view>, Codec::Error> Codec::Call::read_string8() const noexcept {
    StringView value{};
    auto result = checked(native_read_string8(call_, &value), "read string8");
    if (!result) return std::unexpected(std::move(result.error()));
    if (value.size < 0) return std::nullopt;
    return std::string_view{value.data ? value.data : "", static_cast<std::size_t>(value.size)};
}
std::expected<void, Codec::Error> Codec::Call::write_string8(std::optional<std::string_view> value) const noexcept {
    if (value && value->size() > maximum_native_size) return fail(Status::limit_exceeded(), 0, 0);
    const StringView input{value ? value->data() : nullptr, value ? static_cast<std::int32_t>(value->size()) : -1};
    return checked(native_write_string8(call_, &input), "write string8");
}
std::expected<std::optional<std::string_view>, Codec::Error> Codec::Call::copy_string(
        std::optional<std::string_view> value) const noexcept {
    if (value && value->size() > maximum_native_size) {
        auto error = fail(Status::limit_exceeded(), 0, 0);
        return std::unexpected(std::move(error.error()));
    }
    const StringView input{value ? value->data() : nullptr, value ? static_cast<std::int32_t>(value->size()) : -1};
    StringView output{};
    auto result = checked(native_copy_string(call_, &input, &output), "copy string");
    if (!result) return std::unexpected(std::move(result.error()));
    if (output.size < 0) return std::nullopt;
    return std::string_view{output.data ? output.data : "", static_cast<std::size_t>(output.size)};
}
std::expected<std::optional<std::span<const std::int8_t>>, Codec::Error> Codec::Call::read_i8_array() const noexcept {
    I8Array value{};
    auto result = checked(native_read_i8_array(call_, &value), "read i8 array");
    if (!result) return std::unexpected(std::move(result.error()));
    if (value.size < 0) return std::nullopt;
    return std::span<const std::int8_t>{value.data, static_cast<std::size_t>(value.size)};
}
std::expected<void, Codec::Error> Codec::Call::write_i8_array(std::optional<std::span<const std::int8_t>> value) const noexcept {
    if (value && value->size() > maximum_native_size) return fail(Status::limit_exceeded(), 0, 0);
    const I8Array input{value ? value->data() : nullptr, value ? static_cast<std::int32_t>(value->size()) : -1};
    return checked(native_write_i8_array(call_, &input), "write i8 array");
}
std::expected<std::optional<std::span<const std::int32_t>>, Codec::Error> Codec::Call::read_i32_array() const noexcept {
    I32Array value{};
    auto result = checked(native_read_i32_array(call_, &value), "read i32 array");
    if (!result) return std::unexpected(std::move(result.error()));
    if (value.size < 0) return std::nullopt;
    return std::span<const std::int32_t>{value.data, static_cast<std::size_t>(value.size)};
}
std::expected<void, Codec::Error> Codec::Call::write_i32_array(std::optional<std::span<const std::int32_t>> value) const noexcept {
    if (value && value->size() > maximum_native_size) return fail(Status::limit_exceeded(), 0, 0);
    const I32Array input{value ? value->data() : nullptr, value ? static_cast<std::int32_t>(value->size()) : -1};
    return checked(native_write_i32_array(call_, &input), "write i32 array");
}
std::expected<std::optional<std::span<const std::int64_t>>, Codec::Error> Codec::Call::read_i64_array() const noexcept {
    I64Array value{};
    auto result = checked(native_read_i64_array(call_, &value), "read i64 array");
    if (!result) return std::unexpected(std::move(result.error()));
    if (value.size < 0) return std::nullopt;
    return std::span<const std::int64_t>{value.data, static_cast<std::size_t>(value.size)};
}
std::expected<void, Codec::Error> Codec::Call::write_i64_array(std::optional<std::span<const std::int64_t>> value) const noexcept {
    if (value && value->size() > maximum_native_size) return fail(Status::limit_exceeded(), 0, 0);
    const I64Array input{value ? value->data() : nullptr, value ? static_cast<std::int32_t>(value->size()) : -1};
    return checked(native_write_i64_array(call_, &input), "write i64 array");
}
std::expected<std::optional<std::span<const float>>, Codec::Error> Codec::Call::read_f32_array() const noexcept {
    F32Array value{};
    auto result = checked(native_read_f32_array(call_, &value), "read f32 array");
    if (!result) return std::unexpected(std::move(result.error()));
    if (value.size < 0) return std::nullopt;
    return std::span<const float>{value.data, static_cast<std::size_t>(value.size)};
}
std::expected<void, Codec::Error> Codec::Call::write_f32_array(std::optional<std::span<const float>> value) const noexcept {
    if (value && value->size() > maximum_native_size) return fail(Status::limit_exceeded(), 0, 0);
    const F32Array input{value ? value->data() : nullptr, value ? static_cast<std::int32_t>(value->size()) : -1};
    return checked(native_write_f32_array(call_, &input), "write f32 array");
}
std::expected<std::optional<std::span<const double>>, Codec::Error> Codec::Call::read_f64_array() const noexcept {
    F64Array value{};
    auto result = checked(native_read_f64_array(call_, &value), "read f64 array");
    if (!result) return std::unexpected(std::move(result.error()));
    if (value.size < 0) return std::nullopt;
    return std::span<const double>{value.data, static_cast<std::size_t>(value.size)};
}
std::expected<void, Codec::Error> Codec::Call::write_f64_array(std::optional<std::span<const double>> value) const noexcept {
    if (value && value->size() > maximum_native_size) return fail(Status::limit_exceeded(), 0, 0);
    const F64Array input{value ? value->data() : nullptr, value ? static_cast<std::int32_t>(value->size()) : -1};
    return checked(native_write_f64_array(call_, &input), "write f64 array");
}
std::expected<std::optional<std::span<const std::optional<std::string_view>>>, Codec::Error>
Codec::Call::read_string_array() const noexcept {
    if (auto ready = checked(check(call_), "read string array"); !ready)
        return std::unexpected(std::move(ready.error()));
    const auto remaining = remaining_storage(*call_);
    const auto maximum = std::min(call_->limits.max_array_elements,
        remaining / sizeof(std::optional<std::string_view>));
    const auto values = ParcelReader(call_->parcel).read_string_array(
        maximum, std::min(call_->limits.max_string_bytes, remaining), remaining);
    if (!values) {
        auto error = checked(parcel_failure(call_, values.error()), "read string array");
        return std::unexpected(std::move(error.error()));
    }
    if (!*values) return std::nullopt;
    // Construct the typed result directly. ParcelReader's owning vector is a
    // temporary conversion; no C-layout descriptor array is retained here.
    void* storage = nullptr;
    auto allocated = checked(allocate_bytes(call_, (*values)->size() * sizeof(std::optional<std::string_view>),
        &storage), "read string array");
    if (!allocated) return std::unexpected(std::move(allocated.error()));
    auto* output = static_cast<std::optional<std::string_view>*>(storage);
    for (std::size_t index = 0; index < (*values)->size(); ++index) {
        StringView text{};
        auto copied = checked(store_string(call_, (**values)[index], &text), "read string array");
        if (!copied) return std::unexpected(std::move(copied.error()));
        std::construct_at(output + index, text.size < 0 ? std::nullopt :
            std::optional{std::string_view{text.data ? text.data : "", static_cast<std::size_t>(text.size)}});
    }
    return std::span<const std::optional<std::string_view>>{output, (*values)->size()};
}

std::expected<void, Codec::Error> Codec::Call::write_string_array(
        std::optional<std::span<const std::optional<std::string_view>>> value) const noexcept {
    if (auto ready = checked(check(call_), "write string array"); !ready) return ready;
    if (value && (value->size() > call_->limits.max_array_elements ||
        value->size() > call_->limits.max_total_bytes / sizeof(std::optional<std::string_view>)))
        return fail(Status::limit_exceeded(), 0, 0);
    std::size_t total = 0;
    if (value) for (const auto& text : *value) {
        if (!text) continue;
        if (text->size() > call_->limits.max_string_bytes || text->size() > call_->limits.max_total_bytes - total)
            return fail(Status::limit_exceeded(), 0, 0);
        total += text->size();
    }
    const auto result = ParcelWriter(call_->parcel).write_string_array(value,
        call_->limits.max_array_elements, call_->limits.max_string_bytes, call_->limits.max_total_bytes);
    return result ? std::expected<void, Error>{} : checked(parcel_failure(call_, result.error()), "write string array");
}

std::expected<Codec::Binder, Codec::Error> Codec::Call::read_binder() const noexcept {
    AIBinder* value = nullptr;
    auto result = checked(native_read_binder(call_, &value), "read binder");
    if (!result) return std::unexpected(std::move(result.error()));
    return Binder::borrow(value);
}
std::expected<void, Codec::Error> Codec::Call::write_binder(Binder value) const noexcept {
    return checked(native_write_binder(call_, value.native_handle()), "write binder");
}

} // namespace backend::ndk::os
