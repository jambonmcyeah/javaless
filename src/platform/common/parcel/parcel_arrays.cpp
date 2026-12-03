#include <javaless/backend/ndk/parcel/parcel.hpp>

#include <algorithm>
#include <utility>

namespace jl::backend::ndk {
namespace {

constexpr std::int32_t length_wire_bytes = sizeof(std::int32_t);
constexpr std::int64_t wire_padding_mask = length_wire_bytes - 1;
constexpr std::int32_t null_array_length = -1;

[[nodiscard]] std::unexpected<ParcelError> error(ParcelErrorCode code,
    std::int32_t status, std::int32_t position, const char* detail) noexcept {
    return std::unexpected(ParcelError{code, status, position, detail});
}

} // namespace

// Version-independent composition over checked Parcel operations. Native array
// calls and their allocation callbacks stay in the NDK implementation.
ParcelResult<std::int32_t> ParcelReader::array_length(
    std::size_t max_elements, std::int32_t minimum_element_bytes) noexcept {
    const auto start = require_bytes(length_wire_bytes);
    if (!start) return std::unexpected(start.error());
    const auto length = read_i32();
    if (!length) return std::unexpected(length.error());
    const auto rewind = set_position(*start);
    if (!rewind) return std::unexpected(rewind.error());
    if (*length < null_array_length) {
        return error(ParcelErrorCode::invalid_data(), STATUS_BAD_VALUE, *start,
                     "Parcel array has an invalid negative length");
    }
    if (*length >= 0 && static_cast<std::size_t>(*length) > max_elements) {
        return error(ParcelErrorCode::allocation_limit(), STATUS_NO_MEMORY, *start,
                     "Parcel array exceeds the element allocation limit");
    }
    const auto payload = *length < 0 ? std::int64_t{0}
        : static_cast<std::int64_t>(*length) * minimum_element_bytes;
    const auto extent = require_bytes(length_wire_bytes + ((payload + wire_padding_mask) & ~wire_padding_mask));
    if (!extent) return std::unexpected(extent.error());
    return *length;
}

ParcelResult<std::optional<std::vector<std::optional<std::string>>>> ParcelReader::read_string_array(
    std::size_t max_elements, std::size_t max_string_bytes, std::size_t max_total_bytes) noexcept {
    // Each element needs at least its four-byte nullable string length. Use
    // the checked scalar string operation because NDK's array reader inherits
    // readString's malformed-input-as-null behavior for individual strings.
    const auto count = array_length(max_elements, length_wire_bytes);
    if (!count) return std::unexpected(count.error());
    const auto consumed_count = read_i32();
    if (!consumed_count) return std::unexpected(consumed_count.error());
    if (*count == null_array_length) return std::nullopt;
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

} // namespace jl::backend::ndk
