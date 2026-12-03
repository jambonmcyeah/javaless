#include "backend/android17/os/bundle_codec.hpp"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <utility>

namespace backend::android17::os {
namespace {

using Codec = ParcelCodec<std::optional<core::BundleData>>;
using Reader = backend::ndk::os::ParcelReader;
using Error = Codec::Error;
template<class T> using Result = std::expected<T, Error>;

// Format and value tags are pinned to Android 17 BaseBundle.java and Parcel.java.
constexpr std::int32_t java_bundle_magic = 0x4c444e42;
constexpr std::int32_t native_bundle_magic = 0x4c444e44;
constexpr std::int32_t null_bundle_length = -1;
constexpr std::int32_t empty_bundle_length = 0;
constexpr std::int32_t value_tag_null = -1;
constexpr std::int32_t value_tag_string = 0;
constexpr std::int32_t value_tag_integer = 1;
constexpr std::int32_t value_tag_bundle = 3;
constexpr std::int32_t value_tag_long = 6;
constexpr std::int32_t value_tag_float = 7;
constexpr std::int32_t value_tag_double = 8;
constexpr std::int32_t value_tag_boolean = 9;
constexpr std::int32_t value_tag_string_array = 14;
constexpr std::int32_t value_tag_int_array = 18;

// Bounds apply across the complete decoded tree, not separately to every child.
constexpr std::size_t max_frame_bytes = 1024 * 1024;
constexpr std::size_t max_items = 4096;
constexpr std::size_t max_utf8_bytes = 1024 * 1024;
constexpr std::size_t max_owned_storage_bytes = 2 * 1024 * 1024;
constexpr std::size_t max_depth = 16;

struct DecodeState {
    std::size_t items = max_items;
    std::size_t utf8_bytes = max_utf8_bytes;
    std::size_t storage_bytes = max_owned_storage_bytes;
};

[[nodiscard]] std::unexpected<Error> transport(const backend::ndk::os::Parcel::Error& error) noexcept {
    return std::unexpected(Error{std::in_place_type<backend::ndk::os::Parcel::Error>, error});
}

[[nodiscard]] std::unexpected<Error> format(BundleErrorCode code, std::int32_t position,
        const char* detail, std::optional<std::int32_t> tag = std::nullopt) noexcept {
    return std::unexpected(Error{std::in_place_type<BundleError>, code, position, tag, detail});
}

[[nodiscard]] Result<void> charge(std::size_t& remaining, std::size_t amount,
                                  std::int32_t position, const char* detail) noexcept {
    if (amount > remaining) return format(BundleErrorCode::limit_exceeded(), position, detail);
    remaining -= amount;
    return {};
}

[[nodiscard]] Result<void> charge_string(DecodeState& state,
        const std::optional<std::string>& text, std::int32_t position) noexcept {
    if (!text) return {};
    if (auto result = charge(state.utf8_bytes, text->size(), position,
                             "Bundle exceeds its total decoded UTF-8 limit"); !result) return result;
    // Count capacity, including the terminator, even for small-string storage.
    // This deliberately overcounts inline storage instead of hiding it.
    return charge(state.storage_bytes, text->capacity() + 1, position,
                  "Bundle exceeds its total owned storage limit");
}

[[nodiscard]] Result<std::optional<std::string>> read_string(Reader& reader,
                                                             DecodeState& state) noexcept {
    const auto start = reader.position();
    const auto maximum = std::min(state.utf8_bytes, state.storage_bytes);
    auto value = reader.read_string(maximum);
    if (!value) return transport(value.error());
    if (auto result = charge_string(state, *value, start); !result) return std::unexpected(result.error());
    return std::move(*value);
}

[[nodiscard]] Result<std::optional<core::BundleData>> read_bundle(
    Reader& reader, DecodeState& state, std::size_t depth) noexcept;

[[nodiscard]] Result<core::BundleValue> read_value(Reader& reader, DecodeState& state,
                                                  std::size_t depth) noexcept {
    const auto start = reader.position();
    const auto tag = reader.read_i32();
    if (!tag) return transport(tag.error());
    switch (*tag) {
        case value_tag_null: return core::BundleValue{std::monostate{}};
        case value_tag_string: {
            auto value = read_string(reader, state);
            if (!value) return std::unexpected(value.error());
            if (!*value) return core::BundleValue{std::monostate{}};
            return core::BundleValue{std::in_place_type<std::string>, std::move(**value)};
        }
        case value_tag_integer: {
            const auto value = reader.read_i32();
            if (!value) return transport(value.error());
            return core::BundleValue{std::in_place_type<std::int32_t>, *value};
        }
        case value_tag_bundle: {
            auto value = read_bundle(reader, state, depth + 1);
            if (!value) return std::unexpected(value.error());
            if (!*value) return core::BundleValue{std::monostate{}};
            return core::BundleValue{std::in_place_type<core::BundleData>, std::move(**value)};
        }
        case value_tag_long: {
            const auto value = reader.read_i64();
            if (!value) return transport(value.error());
            return core::BundleValue{std::in_place_type<std::int64_t>, *value};
        }
        case value_tag_float: {
            const auto value = reader.read_float();
            if (!value) return transport(value.error());
            return core::BundleValue{std::in_place_type<float>, *value};
        }
        case value_tag_double: {
            const auto value = reader.read_double();
            if (!value) return transport(value.error());
            return core::BundleValue{std::in_place_type<double>, *value};
        }
        case value_tag_boolean: {
            const auto value = reader.read_bool();
            if (!value) return transport(value.error());
            return core::BundleValue{std::in_place_type<bool>, *value};
        }
        case value_tag_string_array: {
            auto value = reader.read_string_array(state.items,
                std::min(state.utf8_bytes, state.storage_bytes), state.utf8_bytes);
            if (!value) return transport(value.error());
            if (!*value) return core::BundleValue{std::monostate{}};
            auto& array = **value;
            if (auto result = charge(state.items, array.size(), start,
                                     "Bundle exceeds its total item limit"); !result) {
                return std::unexpected(result.error());
            }
            if (auto result = charge(state.storage_bytes, array.capacity() * sizeof(array[0]), start,
                                     "Bundle exceeds its total owned storage limit"); !result) {
                return std::unexpected(result.error());
            }
            for (const auto& text : array) {
                if (auto result = charge_string(state, text, start); !result) return std::unexpected(result.error());
            }
            return core::BundleValue{std::in_place_type<core::BundleStringArray>, std::move(array)};
        }
        case value_tag_int_array: {
            auto value = reader.read_i32_array(std::min(state.items, state.storage_bytes / sizeof(std::int32_t)));
            if (!value) return transport(value.error());
            if (!*value) return core::BundleValue{std::monostate{}};
            auto& array = **value;
            if (auto result = charge(state.items, array.size(), start,
                                     "Bundle exceeds its total item limit"); !result) {
                return std::unexpected(result.error());
            }
            if (auto result = charge(state.storage_bytes, array.capacity() * sizeof(array[0]), start,
                                     "Bundle exceeds its total owned storage limit"); !result) {
                return std::unexpected(result.error());
            }
            return core::BundleValue{std::in_place_type<std::vector<std::int32_t>>, std::move(array)};
        }
        default:
            return format(BundleErrorCode::unsupported_type(), start,
                          "Java Bundle value type has no implemented codec", *tag);
    }
}

[[nodiscard]] Result<void> validate_unique_keys(const core::BundleData& bundle,
        DecodeState& state, std::int32_t position) noexcept {
    // Preserve original entry order. Sorting indices gives bounded O(n log n)
    // validation without retaining a second copy of every decoded string.
    if (auto result = charge(state.storage_bytes, bundle.entries.size() * sizeof(std::size_t), position,
                             "Bundle exceeds its total owned storage limit"); !result) return result;
    std::vector<std::size_t> order(bundle.entries.size());
    std::iota(order.begin(), order.end(), std::size_t{});
    std::sort(order.begin(), order.end(), [&](std::size_t left, std::size_t right) noexcept {
        return bundle.entries[left].key < bundle.entries[right].key;
    });
    for (std::size_t index = 1; index < order.size(); ++index) {
        if (bundle.entries[order[index - 1]].key == bundle.entries[order[index]].key) {
            return format(BundleErrorCode::duplicate_key(), position, "Java Bundle contains duplicate keys");
        }
    }
    return {};
}

[[nodiscard]] Result<std::optional<core::BundleData>> read_bundle(
        Reader& reader, DecodeState& state, std::size_t depth) noexcept {
    const auto start = reader.position();
    const auto length = reader.read_i32();
    if (!length) return transport(length.error());
    if (*length == null_bundle_length) return std::optional<core::BundleData>{};
    if (*length < 0 || *length % 4 != 0) {
        return format(BundleErrorCode::invalid_frame(), start, "Java Bundle length is negative or unaligned");
    }
    if (depth >= max_depth) {
        return format(BundleErrorCode::limit_exceeded(), start, "Java Bundle exceeds its nesting limit");
    }
    if (*length == empty_bundle_length) return std::optional<core::BundleData>{std::in_place};
    if (static_cast<std::size_t>(*length) > max_frame_bytes) {
        return format(BundleErrorCode::limit_exceeded(), start, "Java Bundle frame exceeds its byte limit");
    }
    const auto magic = reader.read_i32();
    if (!magic) return transport(magic.error());
    if (*magic == native_bundle_magic) {
        return format(BundleErrorCode::unsupported_encoding(), start + 4,
                      "Native Bundle encoding is not implemented by the Java Bundle codec");
    }
    if (*magic != java_bundle_magic) {
        return format(BundleErrorCode::invalid_frame(), start + 4, "Java Bundle magic does not match BNDL");
    }
    const auto payload_start = reader.position();
    // The mHasIntent boolean follows the length-framed payload. Never let a
    // truncated child borrow its parent's trailer or the following argument.
    if (static_cast<std::int64_t>(*length) + 4 >
            static_cast<std::int64_t>(reader.size()) - payload_start) {
        return format(BundleErrorCode::invalid_frame(), start, "Java Bundle payload or trailer is truncated");
    }
    const auto end = payload_start + *length;
    auto bounded = reader.bounded(end);
    if (!bounded) return transport(bounded.error());
    auto& payload = *bounded;
    const auto count = payload.read_i32();
    if (!count) return transport(count.error());
    if (*count < 0 || static_cast<std::int64_t>(*count) * 8 > payload.size() - payload.position()) {
        return format(BundleErrorCode::invalid_frame(), payload_start, "Java Bundle entry count cannot fit its payload");
    }
    const auto entries = static_cast<std::size_t>(*count);
    if (auto result = charge(state.items, entries, payload_start,
                             "Bundle exceeds its total item limit"); !result) {
        return std::unexpected(result.error());
    }
    if (auto result = charge(state.storage_bytes, entries * sizeof(core::BundleEntry), payload_start,
                             "Bundle exceeds its total owned storage limit"); !result) {
        return std::unexpected(result.error());
    }
    core::BundleData bundle;
    bundle.entries.reserve(entries);
    if (auto result = charge(state.storage_bytes, (bundle.entries.capacity() - entries) * sizeof(core::BundleEntry),
                             payload_start, "Bundle exceeds its total owned storage limit"); !result) {
        return std::unexpected(result.error());
    }
    for (std::size_t index = 0; index < entries; ++index) {
        auto key = read_string(payload, state);
        if (!key) return std::unexpected(key.error());
        auto value = read_value(payload, state, depth);
        if (!value) return std::unexpected(value.error());
        bundle.entries.push_back({std::move(*key), std::move(*value)});
    }
    if (payload.position() != end) {
        return format(BundleErrorCode::invalid_frame(), payload.position(), "Java Bundle payload has unconsumed bytes");
    }
    if (auto result = validate_unique_keys(bundle, state, start); !result) return std::unexpected(result.error());
    const auto has_intent = reader.read_bool();
    if (!has_intent) return transport(has_intent.error());
    bundle.has_intent = *has_intent;
    return std::optional<core::BundleData>{std::move(bundle)};
}

} // namespace

std::expected<std::optional<core::BundleData>, Codec::Error> Codec::read(backend::ndk::os::Parcel& parcel) noexcept {
    backend::ndk::os::ParcelReader reader{parcel};
    const auto start = reader.position();
    DecodeState state;
    auto result = read_bundle(reader, state, 0);
    if (!result) {
        if (auto restored = reader.set_position(start); !restored) return transport(restored.error());
    }
    return result;
}

} // namespace backend::android17::os
