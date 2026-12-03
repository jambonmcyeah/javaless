#include <backend/ndk/os/parcel.hpp>

#include <limits>
#include <utility>

namespace backend::ndk::os {
namespace {

constexpr auto max_position = std::numeric_limits<std::int32_t>::max();
// Parcel booleans and floats occupy a 32-bit word; doubles occupy 64 bits.
constexpr std::int32_t int32_wire_bytes = sizeof(std::int32_t);
constexpr std::int32_t int64_wire_bytes = sizeof(std::int64_t);

[[nodiscard]] std::unexpected<Parcel::Error> error(Parcel::ErrorCode code,
    binder_status_t status, std::int32_t position, const char* detail) noexcept {
    return std::unexpected(Parcel::Error{code, status, position, detail});
}

struct StringAllocation {
    std::optional<std::string> value;
    std::size_t max_bytes;
    bool called = false;
    bool limit_exceeded = false;
    bool invalid = false;
};

bool allocate_string(void* context, std::int32_t length, char** buffer) noexcept {
    auto& allocation = *static_cast<StringAllocation*>(context);
    if (allocation.called) {
        allocation.invalid = true;
        return false;
    }
    allocation.called = true;
    if (length == -1) {
        return true;
    }
    if (length <= 0 || buffer == nullptr) {
        allocation.invalid = true;
        return false;
    }
    const auto bytes = static_cast<std::size_t>(length);
    if (bytes - 1 > allocation.max_bytes) {
        allocation.limit_exceeded = true;
        *buffer = nullptr;
        return false;
    }
    // Include the NUL in the writable string, then remove it after NDK returns.
    // Unexpected allocation exceptions deliberately terminate at this boundary.
    allocation.value.emplace(bytes, '\0');
    *buffer = allocation.value->data();
    return true;
}

} // namespace

std::expected<core::owned<Parcel>, Parcel::Error> Parcel::create() noexcept {
    auto* parcel = AParcel_create();
    if (parcel == nullptr) {
        return error(Parcel::ErrorCode::native_failure(), STATUS_NO_MEMORY, -1,
                     "AParcel_create returned null");
    }
    return core::owned<Parcel>::adopt(Parcel{parcel});
}

std::expected<core::owned<Parcel>, Parcel::Error> Parcel::from_bytes(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() > static_cast<std::size_t>(max_position)) {
        return error(Parcel::ErrorCode::invalid_argument(), STATUS_BAD_VALUE, 0,
                     "Parcel byte buffer exceeds the NDK position range");
    }
    if (bytes.size() % 4 != 0) {
        return error(Parcel::ErrorCode::invalid_argument(), STATUS_BAD_VALUE, 0,
                     "Parcel byte buffer must contain whole four-byte wire units");
    }
    auto parcel = create();
    if (!parcel || bytes.empty()) {
        return parcel;
    }
    auto* native = (*parcel)->native_handle();
    const auto status = AParcel_unmarshal(native, bytes.data(), bytes.size());
    if (status != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), status, AParcel_getDataPosition(native),
                     "AParcel_unmarshal failed");
    }
    if (AParcel_getDataSize(native) != static_cast<std::int32_t>(bytes.size())) {
        return error(Parcel::ErrorCode::invalid_data(), STATUS_BAD_VALUE,
                     AParcel_getDataPosition(native), "AParcel_unmarshal changed the byte extent");
    }
    const auto rewind = AParcel_setDataPosition(native, 0);
    if (rewind != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), rewind, AParcel_getDataPosition(native),
                     "AParcel_setDataPosition failed after unmarshalling");
    }
    return parcel;
}

ParcelReader::ParcelReader(const AParcel* parcel) noexcept
    : parcel_(parcel), limit_(parcel ? AParcel_getDataSize(parcel) : -1),
      original_size_(limit_) {}

std::int32_t ParcelReader::position() const noexcept {
    return parcel_ ? AParcel_getDataPosition(parcel_) : -1;
}

std::expected<std::int32_t, Parcel::Error> ParcelReader::require_bytes(std::int64_t bytes) const noexcept {
    if (parcel_ == nullptr) {
        return error(Parcel::ErrorCode::null_parcel(), STATUS_UNEXPECTED_NULL, -1,
                     "Parcel reader has no parcel");
    }
    const auto current = position();
    if (limit_ < 0 || AParcel_getDataSize(parcel_) != original_size_) {
        return error(Parcel::ErrorCode::data_changed(), STATUS_INVALID_OPERATION, current,
                     "Parcel size changed after the reader was created");
    }
    if (current < 0 || current > limit_) {
        return error(Parcel::ErrorCode::out_of_bounds(), STATUS_BAD_VALUE, current,
                     "Parcel cursor is outside the initial read extent");
    }
    if (bytes < 0) {
        return error(Parcel::ErrorCode::invalid_argument(), STATUS_BAD_VALUE, current,
                     "Parcel byte count must not be negative");
    }
    if (bytes > static_cast<std::int64_t>(limit_) - current) {
        return error(Parcel::ErrorCode::out_of_bounds(), STATUS_NOT_ENOUGH_DATA, current,
                     "Parcel read exceeds the initial read extent");
    }
    return current;
}

std::expected<ParcelReader, Parcel::Error> ParcelReader::bounded(std::int32_t end_position) const noexcept {
    const auto current = require_bytes(0);
    if (!current) return std::unexpected(current.error());
    if (end_position < *current || end_position > limit_) {
        return error(Parcel::ErrorCode::out_of_bounds(), STATUS_BAD_VALUE, *current,
                     "Parcel subframe exceeds its parent's read extent");
    }
    auto result = *this;
    result.limit_ = end_position;
    return result;
}

std::expected<void, Parcel::Error> ParcelReader::set_position(std::int32_t target) noexcept {
    const auto current = require_bytes(0);
    if (!current) {
        return std::unexpected(current.error());
    }
    if (target < 0 || target > limit_) {
        return error(Parcel::ErrorCode::out_of_bounds(), STATUS_BAD_VALUE, *current,
                     "Parcel seek exceeds the initial read extent");
    }
    const auto status = AParcel_setDataPosition(parcel_, target);
    if (status != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), status, position(),
                     "AParcel_setDataPosition failed");
    }
    return {};
}

std::expected<void, Parcel::Error> ParcelReader::skip_bytes(std::int64_t bytes) noexcept {
    const auto current = require_bytes(bytes);
    if (!current) {
        return std::unexpected(current.error());
    }
    return set_position(static_cast<std::int32_t>(*current + bytes));
}

template<detail::ParcelScalar T, auto Read>
std::expected<T, Parcel::Error> ParcelReader::read_value(std::int32_t bytes) noexcept {
    const auto current = require_bytes(bytes);
    if (!current) {
        return std::unexpected(current.error());
    }
    T value{};
    const auto status = Read(parcel_, &value);
    if (status != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), status, position(),
                     "NDK Parcel scalar read failed");
    }
    return value;
}

std::expected<std::int32_t, Parcel::Error> ParcelReader::read_i32() noexcept {
    return read_value<std::int32_t, AParcel_readInt32>(int32_wire_bytes);
}

std::expected<std::int64_t, Parcel::Error> ParcelReader::read_i64() noexcept {
    return read_value<std::int64_t, AParcel_readInt64>(int64_wire_bytes);
}

std::expected<bool, Parcel::Error> ParcelReader::read_bool() noexcept {
    return read_value<bool, AParcel_readBool>(int32_wire_bytes);
}

std::expected<float, Parcel::Error> ParcelReader::read_float() noexcept {
    return read_value<float, AParcel_readFloat>(int32_wire_bytes);
}

std::expected<double, Parcel::Error> ParcelReader::read_double() noexcept {
    return read_value<double, AParcel_readDouble>(int64_wire_bytes);
}

std::expected<std::optional<std::string>, Parcel::Error> ParcelReader::read_string(std::size_t max_bytes) noexcept {
    const auto start = require_bytes(4);
    if (!start) {
        return std::unexpected(start.error());
    }
    if (*start % alignof(char16_t) != 0) {
        return error(Parcel::ErrorCode::invalid_data(), STATUS_BAD_VALUE, *start,
                     "Parcel string cursor is not aligned for the native UTF-16 reader");
    }

    // NDK's readString treats a failed readString16Inplace as null. Validate the
    // length/extent through NDK primitives first so truncated data cannot turn
    // into success; leave all actual text conversion with AParcel_readString.
    const auto units = read_i32();
    if (!units) {
        return std::unexpected(units.error());
    }
    const auto rewind = set_position(*start);
    if (!rewind) {
        return std::unexpected(rewind.error());
    }
    if (*units < -1) {
        return error(Parcel::ErrorCode::invalid_data(), STATUS_BAD_VALUE, *start,
                     "Parcel string has an invalid negative length");
    }
    const auto payload_bytes = *units < 0 ? std::int64_t{0}
        : (static_cast<std::int64_t>(*units) + 1) * 2;
    const auto padded_bytes = (payload_bytes + 3) & ~std::int64_t{3};
    const auto available = require_bytes(4 + padded_bytes);
    if (!available) {
        return std::unexpected(available.error());
    }

    StringAllocation allocation{.value = {}, .max_bytes = max_bytes};
    const auto status = AParcel_readString(parcel_, &allocation, allocate_string);
    if (allocation.limit_exceeded) {
        return error(Parcel::ErrorCode::allocation_limit(), status, position(),
                     "Parcel string exceeds the UTF-8 allocation limit");
    }
    if (status != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), status, position(),
                     "AParcel_readString failed");
    }
    if (!allocation.called || allocation.invalid ||
        (*units >= 0 && !allocation.value) || (*units == -1 && allocation.value)) {
        return error(Parcel::ErrorCode::invalid_data(), STATUS_BAD_VALUE, position(),
                     "AParcel_readString returned a malformed string as null");
    }
    if (allocation.value) {
        if (allocation.value->back() != '\0') {
            return error(Parcel::ErrorCode::invalid_data(), STATUS_BAD_VALUE, position(),
                         "AParcel_readString did not terminate its UTF-8 result");
        }
        allocation.value->pop_back();
    }
    return std::move(allocation.value);
}

std::int32_t ParcelWriter::position() const noexcept {
    return parcel_ ? AParcel_getDataPosition(parcel_) : -1;
}

std::int32_t ParcelWriter::size() const noexcept {
    return parcel_ ? AParcel_getDataSize(parcel_) : -1;
}

std::expected<std::int32_t, Parcel::Error> ParcelWriter::require_space(std::int64_t bytes) const noexcept {
    if (parcel_ == nullptr) {
        return error(Parcel::ErrorCode::null_parcel(), STATUS_UNEXPECTED_NULL, -1,
                     "Parcel writer has no parcel");
    }
    const auto current = position();
    const auto extent = size();
    if (current < 0 || extent < 0 || current > extent) {
        return error(Parcel::ErrorCode::out_of_bounds(), STATUS_BAD_VALUE, current,
                     "Parcel cursor is outside its writable extent");
    }
    if (bytes < 0 || bytes > static_cast<std::int64_t>(max_position) - current) {
        return error(Parcel::ErrorCode::out_of_bounds(), STATUS_BAD_VALUE, current,
                     "Parcel write exceeds the NDK position range");
    }
    return current;
}

std::expected<void, Parcel::Error> ParcelWriter::set_position(std::int32_t target) noexcept {
    const auto current = require_space(0);
    if (!current) {
        return std::unexpected(current.error());
    }
    if (target < 0 || target > size()) {
        return error(Parcel::ErrorCode::out_of_bounds(), STATUS_BAD_VALUE, *current,
                     "Parcel seek exceeds its written extent");
    }
    const auto status = AParcel_setDataPosition(parcel_, target);
    if (status != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), status, position(),
                     "AParcel_setDataPosition failed");
    }
    return {};
}

template<detail::ParcelScalar T, auto Write>
std::expected<void, Parcel::Error> ParcelWriter::write_value(T value, std::int32_t bytes) noexcept {
    const auto current = require_space(bytes);
    if (!current) {
        return std::unexpected(current.error());
    }
    const auto status = Write(parcel_, value);
    if (status != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), status, position(),
                     "NDK Parcel scalar write failed");
    }
    return {};
}

std::expected<void, Parcel::Error> ParcelWriter::write_i32(std::int32_t value) noexcept {
    return write_value<std::int32_t, AParcel_writeInt32>(value, int32_wire_bytes);
}

std::expected<void, Parcel::Error> ParcelWriter::write_i64(std::int64_t value) noexcept {
    return write_value<std::int64_t, AParcel_writeInt64>(value, int64_wire_bytes);
}

std::expected<void, Parcel::Error> ParcelWriter::write_bool(bool value) noexcept {
    return write_value<bool, AParcel_writeBool>(value, int32_wire_bytes);
}

std::expected<void, Parcel::Error> ParcelWriter::write_float(float value) noexcept {
    return write_value<float, AParcel_writeFloat>(value, int32_wire_bytes);
}

std::expected<void, Parcel::Error> ParcelWriter::write_double(double value) noexcept {
    return write_value<double, AParcel_writeDouble>(value, int64_wire_bytes);
}

std::expected<void, Parcel::Error> ParcelWriter::write_string(std::optional<std::string_view> value,
                                            std::size_t max_bytes) noexcept {
    const auto current = require_space(4);
    if (!current) {
        return std::unexpected(current.error());
    }
    if (*current % alignof(char16_t) != 0) {
        return error(Parcel::ErrorCode::invalid_argument(), STATUS_BAD_VALUE, *current,
                     "Parcel string cursor is not aligned for the native UTF-16 writer");
    }
    if (value && (value->size() > max_bytes ||
                  value->size() > static_cast<std::size_t>(max_position))) {
        return error(Parcel::ErrorCode::allocation_limit(), STATUS_NO_MEMORY, *current,
                     "Parcel string exceeds the UTF-8 allocation limit");
    }
    if (value) {
        // Each valid UTF-8 byte produces at most one UTF-16 code unit. Bound the
        // padded worst-case wire extent before NDK writes any length prefix.
        const auto bytes = (static_cast<std::int64_t>(value->size()) + 1) * 2;
        const auto extent = require_space(4 + ((bytes + 3) & ~std::int64_t{3}));
        if (!extent) {
            return std::unexpected(extent.error());
        }
    }
    const std::string terminated = value ? std::string{*value} : std::string{};
    const auto status = AParcel_writeString(parcel_, value ? terminated.c_str() : nullptr,
        value ? static_cast<std::int32_t>(value->size()) : -1);
    if (status != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), status, position(),
                     "AParcel_writeString failed");
    }
    return {};
}

} // namespace backend::ndk::os
