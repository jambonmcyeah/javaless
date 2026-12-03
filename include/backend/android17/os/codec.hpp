#pragma once

#include <backend/android17/os/codec_abi.h>
#include <core/owned.hpp>
#include <core/parcel_semantics.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>

struct AParcel;

namespace backend::android17::os {

namespace detail { struct CodecAccess; }

class [[clang::trivial_abi]] CodecStatus final {
public:
    [[nodiscard]] static constexpr CodecStatus ok() noexcept { return CodecStatus(JAVALESS_CODEC_OK); }
    [[nodiscard]] static constexpr CodecStatus invalid_argument() noexcept { return CodecStatus(JAVALESS_CODEC_INVALID_ARGUMENT); }
    [[nodiscard]] static constexpr CodecStatus parcel_error() noexcept { return CodecStatus(JAVALESS_CODEC_PARCEL_ERROR); }
    [[nodiscard]] static constexpr CodecStatus limit_exceeded() noexcept { return CodecStatus(JAVALESS_CODEC_LIMIT_EXCEEDED); }
    [[nodiscard]] static constexpr CodecStatus invalid_value() noexcept { return CodecStatus(JAVALESS_CODEC_INVALID_VALUE); }
    [[nodiscard]] static constexpr CodecStatus unsupported() noexcept { return CodecStatus(JAVALESS_CODEC_UNSUPPORTED); }
    [[nodiscard]] static constexpr CodecStatus invalid_abi() noexcept { return CodecStatus(JAVALESS_CODEC_INVALID_ABI); }
    [[nodiscard]] static constexpr CodecStatus remote_exception() noexcept { return CodecStatus(JAVALESS_CODEC_REMOTE_EXCEPTION); }
    [[nodiscard]] static constexpr CodecStatus resource_exhausted() noexcept { return CodecStatus(JAVALESS_CODEC_RESOURCE_EXHAUSTED); }
    [[nodiscard, clang::always_inline]] constexpr std::int32_t diagnostic_code() const noexcept { return value_; }
    [[clang::always_inline]] friend constexpr bool operator==(CodecStatus, CodecStatus) noexcept = default;

private:
    friend struct detail::CodecAccess;
    explicit constexpr CodecStatus(std::int32_t value) noexcept : value_(value) {}
    std::int32_t value_;
};

struct CodecError {
    static constexpr std::size_t max_operation_bytes = 256;

    CodecError(CodecStatus code_value, std::string_view operation_name,
               std::uint32_t location = 0, std::int32_t byte_position = -1,
               std::optional<core::semantic::ParcelError> parcel = std::nullopt,
               std::int32_t exception = 0, std::int32_t service_error = 0,
               std::int32_t native = 0) noexcept
        : code(code_value), source_location(location), position(byte_position),
          parcel_error(parcel), exception_code(exception), service_specific_error(service_error),
          native_status(native) {
        operation_size_ = operation_name.size() < max_operation_bytes ? operation_name.size() : max_operation_bytes;
        for (std::size_t index = 0; index < operation_size_; ++index) operation_[index] = operation_name[index];
        operation_truncated_ = operation_name.size() > max_operation_bytes;
    }

    // The diagnostic owns its bounded operation name, including when reporting
    // resource exhaustion. Neither constructing nor copying it allocates.
    [[nodiscard, clang::always_inline]] std::string_view operation() const noexcept {
        return {operation_.data(), operation_size_};
    }
    [[nodiscard, clang::always_inline]] bool operation_truncated() const noexcept { return operation_truncated_; }

    CodecStatus code;
    std::uint32_t source_location = 0;
    std::int32_t position = -1;
    std::optional<core::semantic::ParcelError> parcel_error = std::nullopt;
    std::int32_t exception_code = 0;
    std::int32_t service_specific_error = 0;
    std::int32_t native_status = 0;

private:
    std::array<char, max_operation_bytes> operation_{};
    std::size_t operation_size_ = 0;
    bool operation_truncated_ = false;
};

struct CodecLimits {
    // Retained decoded payload bytes. NDK conversion uses at most one additional
    // bounded input/result buffer per operation; container bookkeeping is not a
    // payload byte. The allocation count bounds that bookkeeping separately.
    std::size_t max_total_bytes = 16 * 1024 * 1024;
    std::size_t max_string_bytes = 1024 * 1024;
    std::size_t max_array_elements = 65536;
    std::size_t max_allocations = 4096;
    std::size_t max_resources = 256;
    std::uint32_t max_depth = 64;
    std::uint32_t max_steps = 65536;
};

// A borrowed identity for one call context. The factory owns that context, not
// its AParcel. Keep the supplied Parcel alive, and use its cursor exclusively,
// until the owner is released. Decoded views and native resources belong to the
// call and expire on reset, any failure, or release. Copying a view never retains
// the context. Use an independent owned context for simultaneously live results.
class [[clang::trivial_abi]] CodecCall final {
public:
    constexpr CodecCall() noexcept = default;
    [[nodiscard]] static std::expected<core::owned<CodecCall>, CodecError> create(
        AParcel* parcel, CodecLimits limits = {}) noexcept;
    [[nodiscard, clang::always_inline]] javaless_codec_call* native_handle() const noexcept { return call_; }
    [[nodiscard]] std::expected<void, CodecError> reset() const noexcept;
    void release() noexcept;

private:
    explicit CodecCall(javaless_codec_call* call) noexcept : call_(call) {}
    javaless_codec_call* call_ = nullptr;
};

static_assert(core::Reference<CodecCall>);
static_assert(sizeof(CodecCall) == sizeof(void*));
static_assert(sizeof(core::owned<CodecCall>) == sizeof(void*));

namespace detail {

// The C integer status is converted once at the native ABI boundary. Public
// generated C++ operations return the exact backend status factory type and
// retain the original Parcel error, including unknown native failures.
[[nodiscard]] std::expected<void, CodecError> check_call_status(
    javaless_codec_call* call, javaless_codec_status status,
    std::string_view operation) noexcept;

} // namespace detail
} // namespace backend::android17::os
