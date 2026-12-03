#pragma once

#include <javaless/backend/ndk/parcel/parcel.hpp>
#include <javaless/backend/parcel/codec.hpp>
#include <javaless/core/bundle_data.hpp>

#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>
#include <variant>

namespace jl::backend::android17 {

class [[clang::trivial_abi]] BundleErrorCode final {
public:
    [[nodiscard]] static constexpr BundleErrorCode unsupported_type() noexcept { return BundleErrorCode(Value::unsupported_type); }
    [[nodiscard]] static constexpr BundleErrorCode unsupported_encoding() noexcept { return BundleErrorCode(Value::unsupported_encoding); }
    [[nodiscard]] static constexpr BundleErrorCode invalid_frame() noexcept { return BundleErrorCode(Value::invalid_frame); }
    [[nodiscard]] static constexpr BundleErrorCode invalid_value() noexcept { return BundleErrorCode(Value::invalid_value); }
    [[nodiscard]] static constexpr BundleErrorCode limit_exceeded() noexcept { return BundleErrorCode(Value::limit_exceeded); }
    [[nodiscard]] static constexpr BundleErrorCode duplicate_key() noexcept { return BundleErrorCode(Value::duplicate_key); }
    friend constexpr bool operator==(BundleErrorCode, BundleErrorCode) noexcept = default;
private:
    enum class Value { unsupported_type, unsupported_encoding, invalid_frame, invalid_value, limit_exceeded, duplicate_key };
    explicit constexpr BundleErrorCode(Value value) noexcept : value_(value) {}
    Value value_;
};

struct BundleError {
    BundleErrorCode code;
    std::int32_t position;
    std::optional<std::int32_t> value_tag;
    const char* detail;

    [[nodiscard]] constexpr std::string_view message() const noexcept {
        return detail == nullptr ? std::string_view{} : std::string_view(detail);
    }
};

template<backend::ParcelValue T>
struct ParcelCodec;

// This codec decodes the explicitly supported Java Bundle subset into actual
// owned values. It is deliberately read-only: no arbitrary Parcelable support,
// writer, generated-code ABI, Configuration layout, or success-returning skip.
template<>
struct ParcelCodec<std::optional<core::BundleData>> final {
    using Error = std::variant<ndk::ParcelError, BundleError>;

    [[nodiscard]] static std::expected<std::optional<core::BundleData>, Error> read(ndk::Parcel& parcel) noexcept;
};

} // namespace jl::backend::android17
