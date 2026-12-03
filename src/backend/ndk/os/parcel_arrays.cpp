#include <backend/ndk/os/parcel.hpp>

#include <limits>
#include <utility>

namespace backend::ndk::os {
namespace {

constexpr auto max_position = std::numeric_limits<std::int32_t>::max();

[[nodiscard]] std::unexpected<Parcel::Error> error(Parcel::ErrorCode code,
    binder_status_t status, std::int32_t position, const char* detail) noexcept {
    return std::unexpected(Parcel::Error{code, status, position, detail});
}

template<detail::ParcelArrayElement T>
struct ArrayAllocation {
    std::optional<std::vector<T>> value;
    std::int32_t expected_length;
    bool called = false;
    bool invalid = false;
};

template<detail::ParcelArrayElement T>
bool allocate_array(void* context, std::int32_t length, T** buffer) noexcept {
    auto& allocation = *static_cast<ArrayAllocation<T>*>(context);
    if (allocation.called || length != allocation.expected_length || buffer == nullptr) {
        allocation.invalid = true;
        return false;
    }
    allocation.called = true;
    *buffer = nullptr;
    if (length == -1) return true;
    // Counts and the complete wire extent are checked before entering NDK.
    // Unexpected allocation exceptions deliberately terminate here.
    allocation.value.emplace(static_cast<std::size_t>(length));
    *buffer = allocation.value->data();
    return true;
}

const char* string_element(const void* context, std::size_t index, std::int32_t* length) noexcept {
    const auto values = *static_cast<const std::span<const std::optional<std::string_view>>*>(context);
    const auto value = values[index];
    *length = value ? static_cast<std::int32_t>(value->size()) : -1;
    if (!value) return nullptr;
    return value->empty() ? "" : value->data();
}

} // namespace

template<detail::ParcelArrayElement T, auto Read>
std::expected<std::optional<std::vector<T>>, Parcel::Error> ParcelReader::read_array(std::size_t max_elements) noexcept {
    const auto length = array_length(max_elements, sizeof(T));
    if (!length) return std::unexpected(length.error());
    ArrayAllocation<T> allocation{.value = {}, .expected_length = *length};
    const auto status = Read(parcel_, &allocation, allocate_array<T>);
    if (status != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), status, position(), "NDK Parcel array read failed");
    }
    if (!allocation.called || allocation.invalid) {
        return error(Parcel::ErrorCode::invalid_data(), STATUS_BAD_VALUE, position(),
                     "NDK Parcel array allocator returned an inconsistent result");
    }
    return std::move(allocation.value);
}

std::expected<std::optional<std::vector<std::int32_t>>, Parcel::Error> ParcelReader::read_i32_array(std::size_t limit) noexcept {
    return read_array<std::int32_t, AParcel_readInt32Array>(limit);
}
std::expected<std::optional<std::vector<std::int64_t>>, Parcel::Error> ParcelReader::read_i64_array(std::size_t limit) noexcept {
    return read_array<std::int64_t, AParcel_readInt64Array>(limit);
}
std::expected<std::optional<std::vector<float>>, Parcel::Error> ParcelReader::read_float_array(std::size_t limit) noexcept {
    return read_array<float, AParcel_readFloatArray>(limit);
}
std::expected<std::optional<std::vector<double>>, Parcel::Error> ParcelReader::read_double_array(std::size_t limit) noexcept {
    return read_array<double, AParcel_readDoubleArray>(limit);
}
std::expected<std::optional<std::vector<std::int8_t>>, Parcel::Error> ParcelReader::read_byte_array(std::size_t limit) noexcept {
    return read_array<std::int8_t, AParcel_readByteArray>(limit);
}

template<detail::ParcelArrayElement T, auto Write>
std::expected<void, Parcel::Error> ParcelWriter::write_array(std::optional<std::span<const T>> value,
    std::size_t max_elements) noexcept {
    const auto start = require_space(4);
    if (!start) return std::unexpected(start.error());
    if (value && (value->size() > max_elements || value->size() > static_cast<std::size_t>(max_position))) {
        return error(Parcel::ErrorCode::allocation_limit(), STATUS_NO_MEMORY, *start,
                     "Parcel array exceeds the element allocation limit");
    }
    const auto length = value ? static_cast<std::int32_t>(value->size()) : -1;
    const auto bytes = value ? static_cast<std::int64_t>(length) * static_cast<std::int64_t>(sizeof(T)) : std::int64_t{0};
    const auto extent = require_space(4 + ((bytes + 3) & ~std::int64_t{3}));
    if (!extent) return std::unexpected(extent.error());
    const auto status = Write(parcel_, value ? value->data() : nullptr, length);
    if (status != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), status, position(), "NDK Parcel array write failed");
    }
    return {};
}

std::expected<void, Parcel::Error> ParcelWriter::write_i32_array(std::optional<std::span<const std::int32_t>> value,
    std::size_t limit) noexcept {
    return write_array<std::int32_t, AParcel_writeInt32Array>(value, limit);
}
std::expected<void, Parcel::Error> ParcelWriter::write_i64_array(std::optional<std::span<const std::int64_t>> value,
    std::size_t limit) noexcept {
    return write_array<std::int64_t, AParcel_writeInt64Array>(value, limit);
}
std::expected<void, Parcel::Error> ParcelWriter::write_float_array(std::optional<std::span<const float>> value,
    std::size_t limit) noexcept {
    return write_array<float, AParcel_writeFloatArray>(value, limit);
}
std::expected<void, Parcel::Error> ParcelWriter::write_double_array(std::optional<std::span<const double>> value,
    std::size_t limit) noexcept {
    return write_array<double, AParcel_writeDoubleArray>(value, limit);
}
std::expected<void, Parcel::Error> ParcelWriter::write_byte_array(std::optional<std::span<const std::int8_t>> value,
    std::size_t limit) noexcept {
    return write_array<std::int8_t, AParcel_writeByteArray>(value, limit);
}

std::expected<void, Parcel::Error> ParcelWriter::write_string_array(
    std::optional<std::span<const std::optional<std::string_view>>> value,
    std::size_t max_elements, std::size_t max_string_bytes, std::size_t max_total_bytes) noexcept {
    const auto start = require_space(4);
    if (!start) return std::unexpected(start.error());
    if (*start % alignof(char16_t) != 0) {
        return error(Parcel::ErrorCode::invalid_argument(), STATUS_BAD_VALUE, *start,
                     "Parcel string array cursor is not aligned for the native UTF-16 writer");
    }
    if (value && (value->size() > max_elements || value->size() > static_cast<std::size_t>(max_position))) {
        return error(Parcel::ErrorCode::allocation_limit(), STATUS_NO_MEMORY, *start,
                     "Parcel string array exceeds the element allocation limit");
    }
    std::size_t remaining = max_total_bytes;
    std::int64_t wire_bytes = 4;
    if (value) {
        for (const auto text : *value) {
            if (text && (text->size() > max_string_bytes || text->size() > remaining ||
                         text->size() > static_cast<std::size_t>(max_position))) {
                return error(Parcel::ErrorCode::allocation_limit(), STATUS_NO_MEMORY, *start,
                             "Parcel string array exceeds its UTF-8 allocation limits");
            }
            if (text) remaining -= text->size();
            const auto payload = text ? (static_cast<std::int64_t>(text->size()) + 1) * 2 : 0;
            wire_bytes += 4 + ((payload + 3) & ~std::int64_t{3});
            const auto extent = require_space(wire_bytes);
            if (!extent) return std::unexpected(extent.error());
        }
    }
    const auto length = value ? static_cast<std::int32_t>(value->size()) : -1;
    const auto status = AParcel_writeStringArray(parcel_, value ? &*value : nullptr, length, string_element);
    if (status != STATUS_OK) {
        return error(Parcel::ErrorCode::native_failure(), status, position(), "NDK Parcel string array write failed");
    }
    return {};
}

} // namespace backend::ndk::os
