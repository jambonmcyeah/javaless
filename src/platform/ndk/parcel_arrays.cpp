#include <javaless/backend/ndk/parcel.hpp>

#include <algorithm>
#include <limits>
#include <utility>

namespace jl::backend::ndk {
namespace {

constexpr auto max_position = std::numeric_limits<std::int32_t>::max();

[[nodiscard]] std::unexpected<ParcelError> error(ParcelErrorCode code,
    binder_status_t status, std::int32_t position, const char* detail) noexcept {
    return std::unexpected(ParcelError{code, status, position, detail});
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

ParcelResult<std::int32_t> ParcelReader::array_length(
    std::size_t max_elements, std::int32_t minimum_element_bytes) noexcept {
    const auto start = require_bytes(4);
    if (!start) return std::unexpected(start.error());
    const auto length = read_i32();
    if (!length) return std::unexpected(length.error());
    const auto rewind = set_position(*start);
    if (!rewind) return std::unexpected(rewind.error());
    if (*length < -1) {
        return error(ParcelErrorCode::invalid_data(), STATUS_BAD_VALUE, *start,
                     "Parcel array has an invalid negative length");
    }
    if (*length >= 0 && static_cast<std::size_t>(*length) > max_elements) {
        return error(ParcelErrorCode::allocation_limit(), STATUS_NO_MEMORY, *start,
                     "Parcel array exceeds the element allocation limit");
    }
    const auto payload = *length < 0 ? std::int64_t{0}
        : static_cast<std::int64_t>(*length) * minimum_element_bytes;
    const auto extent = require_bytes(4 + ((payload + 3) & ~std::int64_t{3}));
    if (!extent) return std::unexpected(extent.error());
    return *length;
}

template<detail::ParcelArrayElement T, auto Read>
ParcelResult<std::optional<std::vector<T>>> ParcelReader::read_array(std::size_t max_elements) noexcept {
    const auto length = array_length(max_elements, sizeof(T));
    if (!length) return std::unexpected(length.error());
    ArrayAllocation<T> allocation{.value = {}, .expected_length = *length};
    const auto status = Read(parcel_, &allocation, allocate_array<T>);
    if (status != STATUS_OK) {
        return error(ParcelErrorCode::native_failure(), status, position(), "NDK Parcel array read failed");
    }
    if (!allocation.called || allocation.invalid) {
        return error(ParcelErrorCode::invalid_data(), STATUS_BAD_VALUE, position(),
                     "NDK Parcel array allocator returned an inconsistent result");
    }
    return std::move(allocation.value);
}

ParcelResult<std::optional<std::vector<std::int32_t>>> ParcelReader::read_i32_array(std::size_t limit) noexcept {
    return read_array<std::int32_t, AParcel_readInt32Array>(limit);
}
ParcelResult<std::optional<std::vector<std::int64_t>>> ParcelReader::read_i64_array(std::size_t limit) noexcept {
    return read_array<std::int64_t, AParcel_readInt64Array>(limit);
}
ParcelResult<std::optional<std::vector<float>>> ParcelReader::read_float_array(std::size_t limit) noexcept {
    return read_array<float, AParcel_readFloatArray>(limit);
}
ParcelResult<std::optional<std::vector<double>>> ParcelReader::read_double_array(std::size_t limit) noexcept {
    return read_array<double, AParcel_readDoubleArray>(limit);
}
ParcelResult<std::optional<std::vector<std::int8_t>>> ParcelReader::read_byte_array(std::size_t limit) noexcept {
    return read_array<std::int8_t, AParcel_readByteArray>(limit);
}

ParcelResult<std::optional<std::vector<std::optional<std::string>>>> ParcelReader::read_string_array(
    std::size_t max_elements, std::size_t max_string_bytes, std::size_t max_total_bytes) noexcept {
    // Each element needs at least its four-byte nullable string length. Use
    // the checked scalar string operation because NDK's array reader inherits
    // readString's malformed-input-as-null behavior for individual strings.
    const auto count = array_length(max_elements, 4);
    if (!count) return std::unexpected(count.error());
    const auto consumed_count = read_i32();
    if (!consumed_count) return std::unexpected(consumed_count.error());
    if (*count == -1) return std::nullopt;
    std::vector<std::optional<std::string>> values;
    values.reserve(static_cast<std::size_t>(*count));
    std::size_t remaining = max_total_bytes;
    for (std::int32_t index = 0; index < *count; ++index) {
        auto value = read_string(std::min(max_string_bytes, remaining));
        if (!value) return std::unexpected(value.error());
        if (*value) remaining -= (*value)->size();
        values.push_back(std::move(*value));
    }
    return std::optional{std::move(values)};
}

template<detail::ParcelArrayElement T, auto Write>
ParcelResult<void> ParcelWriter::write_array(std::optional<std::span<const T>> value,
    std::size_t max_elements) noexcept {
    const auto start = require_space(4);
    if (!start) return std::unexpected(start.error());
    if (value && (value->size() > max_elements || value->size() > static_cast<std::size_t>(max_position))) {
        return error(ParcelErrorCode::allocation_limit(), STATUS_NO_MEMORY, *start,
                     "Parcel array exceeds the element allocation limit");
    }
    const auto length = value ? static_cast<std::int32_t>(value->size()) : -1;
    const auto bytes = value ? static_cast<std::int64_t>(length) * static_cast<std::int64_t>(sizeof(T)) : std::int64_t{0};
    const auto extent = require_space(4 + ((bytes + 3) & ~std::int64_t{3}));
    if (!extent) return std::unexpected(extent.error());
    const auto status = Write(parcel_, value ? value->data() : nullptr, length);
    if (status != STATUS_OK) {
        return error(ParcelErrorCode::native_failure(), status, position(), "NDK Parcel array write failed");
    }
    return {};
}

ParcelResult<void> ParcelWriter::write_i32_array(std::optional<std::span<const std::int32_t>> value,
    std::size_t limit) noexcept {
    return write_array<std::int32_t, AParcel_writeInt32Array>(value, limit);
}
ParcelResult<void> ParcelWriter::write_i64_array(std::optional<std::span<const std::int64_t>> value,
    std::size_t limit) noexcept {
    return write_array<std::int64_t, AParcel_writeInt64Array>(value, limit);
}
ParcelResult<void> ParcelWriter::write_float_array(std::optional<std::span<const float>> value,
    std::size_t limit) noexcept {
    return write_array<float, AParcel_writeFloatArray>(value, limit);
}
ParcelResult<void> ParcelWriter::write_double_array(std::optional<std::span<const double>> value,
    std::size_t limit) noexcept {
    return write_array<double, AParcel_writeDoubleArray>(value, limit);
}
ParcelResult<void> ParcelWriter::write_byte_array(std::optional<std::span<const std::int8_t>> value,
    std::size_t limit) noexcept {
    return write_array<std::int8_t, AParcel_writeByteArray>(value, limit);
}

ParcelResult<void> ParcelWriter::write_string_array(
    std::optional<std::span<const std::optional<std::string_view>>> value,
    std::size_t max_elements, std::size_t max_string_bytes, std::size_t max_total_bytes) noexcept {
    const auto start = require_space(4);
    if (!start) return std::unexpected(start.error());
    if (*start % alignof(char16_t) != 0) {
        return error(ParcelErrorCode::invalid_argument(), STATUS_BAD_VALUE, *start,
                     "Parcel string array cursor is not aligned for the native UTF-16 writer");
    }
    if (value && (value->size() > max_elements || value->size() > static_cast<std::size_t>(max_position))) {
        return error(ParcelErrorCode::allocation_limit(), STATUS_NO_MEMORY, *start,
                     "Parcel string array exceeds the element allocation limit");
    }
    std::size_t remaining = max_total_bytes;
    std::int64_t wire_bytes = 4;
    if (value) {
        for (const auto text : *value) {
            if (text && (text->size() > max_string_bytes || text->size() > remaining ||
                         text->size() > static_cast<std::size_t>(max_position))) {
                return error(ParcelErrorCode::allocation_limit(), STATUS_NO_MEMORY, *start,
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
        return error(ParcelErrorCode::native_failure(), status, position(), "NDK Parcel string array write failed");
    }
    return {};
}

} // namespace jl::backend::ndk
