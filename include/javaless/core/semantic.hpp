#pragma once

#include <javaless/core/build.hpp>

#include <array>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <string>
#include <type_traits>
#include <utility>

namespace jl::semantic {

// Domain tags generate different C++ types from one semantic definition. The
// implicit enum ordinals are an implementation detail, not a numeric SDK ABI.
template<class Provider>
struct FrontendDomain {};

template<class Domain>
inline constexpr bool is_frontend_domain = false;

template<class Provider>
inline constexpr bool is_frontend_domain<FrontendDomain<Provider>> = true;

namespace detail {
struct ErrorCodeAccess;
struct CapabilityAccess;
struct CapabilityStorageAccess;
}

template<class Domain>
struct ErrorCodes {
    class [[clang::trivial_abi]] Code final {
    public:
        [[nodiscard]] static constexpr Code invalid_argument() noexcept { return Code(Value::invalid_argument); }
        [[nodiscard]] static constexpr Code invalid_state() noexcept { return Code(Value::invalid_state); }
        [[nodiscard]] static constexpr Code not_supported() noexcept { return Code(Value::not_supported); }
        [[nodiscard]] static constexpr Code permission_denied() noexcept { return Code(Value::permission_denied); }
        [[nodiscard]] static constexpr Code platform_error() noexcept { return Code(Value::platform_error); }
        [[clang::always_inline]] friend inline constexpr bool operator==(Code, Code) noexcept = default;

    private:
        friend struct detail::ErrorCodeAccess;
        enum class Value {
            invalid_argument, invalid_state, not_supported, permission_denied, platform_error, count,
        };
        explicit constexpr Code(Value value) noexcept : value_(value) {}
        Value value_;
    };
};

template<class Domain>
using ErrorCode = typename ErrorCodes<Domain>::Code;

namespace detail {
struct ErrorCodeAccess final {
    template<class Code>
    [[nodiscard]] [[clang::always_inline]] static inline constexpr auto ordinal(Code code) noexcept {
        return std::to_underlying(code.value_);
    }
    template<class Code>
    [[nodiscard]] static constexpr std::size_t count() noexcept {
        return static_cast<std::size_t>(Code::Value::count);
    }
    template<class ToDomain, class FromDomain>
    [[nodiscard]] [[clang::always_inline]] static inline constexpr ErrorCode<ToDomain> translate(ErrorCode<FromDomain> code) noexcept {
        using To = ErrorCode<ToDomain>;
        return To(static_cast<typename To::Value>(code.value_));
    }
};
} // namespace detail

template<class Domain>
struct Error {
    ErrorCode<Domain> code;
    std::string message;
    int native_code = 0;
};

template<class Domain, class T>
using Result = std::expected<T, Error<Domain>>;

template<class Domain>
using Status = Result<Domain, void>;

template<class FromDomain, class ToDomain>
[[nodiscard]] consteval bool error_codes_correspond() noexcept {
    using From = ErrorCode<FromDomain>;
    using To = ErrorCode<ToDomain>;
    if constexpr (!std::is_same_v<decltype(detail::ErrorCodeAccess::ordinal(From::invalid_argument())),
                                  decltype(detail::ErrorCodeAccess::ordinal(To::invalid_argument()))>) {
        return false;
    }
    // Compare fixed semantic names, not an overridable ordinal-only member list.
    constexpr std::array from{From::invalid_argument(), From::invalid_state(),
        From::not_supported(), From::permission_denied(), From::platform_error()};
    constexpr std::array to{To::invalid_argument(), To::invalid_state(),
        To::not_supported(), To::permission_denied(), To::platform_error()};
    if (from.size() != detail::ErrorCodeAccess::count<From>() ||
        to.size() != detail::ErrorCodeAccess::count<To>() ||
        from.size() != to.size()) return false;
    for (std::size_t index = 0; index < from.size(); ++index) {
        if (detail::ErrorCodeAccess::ordinal(from[index]) != detail::ErrorCodeAccess::ordinal(to[index])) return false;
    }
    return true;
}

template<class ToDomain, class FromDomain>
[[nodiscard]] [[clang::always_inline]] inline constexpr ErrorCode<ToDomain> map_error_code(ErrorCode<FromDomain> code) noexcept {
    static_assert(error_codes_correspond<FromDomain, ToDomain>());
    return detail::ErrorCodeAccess::translate<ToDomain, FromDomain>(code);
}

template<class ToDomain, class FromDomain>
[[nodiscard]] [[clang::always_inline]] inline constexpr Error<ToDomain> map_error(Error<FromDomain> error) noexcept {
    static_assert(error_codes_correspond<FromDomain, ToDomain>());
    return {map_error_code<ToDomain, FromDomain>(error.code),
            std::move(error.message), error.native_code};
}

template<class ToDomain, class FromDomain>
[[nodiscard]] [[clang::always_inline]] inline constexpr Status<ToDomain> map_status(Status<FromDomain> status) noexcept {
    if (status) return {};
    return std::unexpected(map_error<ToDomain>(std::move(status.error())));
}

template<class Domain>
struct Extent {
    std::int32_t width;
    std::int32_t height;
    [[clang::always_inline]] friend inline bool operator==(Extent, Extent) noexcept = default;
};

template<class ToDomain, class FromDomain>
[[nodiscard]] [[clang::always_inline]] inline constexpr Extent<ToDomain> map_extent(Extent<FromDomain> extent) noexcept {
    return {extent.width, extent.height};
}

template<class Domain>
struct CapabilityCodes {
    class [[clang::trivial_abi]] Code final {
    public:
        [[nodiscard]] static constexpr Code activity_lifecycle() noexcept { return Code(Value::activity_lifecycle); }
        [[nodiscard]] static constexpr Code software_window() noexcept { return Code(Value::software_window); }
        [[nodiscard]] static constexpr Code native_window() noexcept { return Code(Value::native_window); }
        [[nodiscard]] static constexpr Code opengl_es() noexcept { return Code(Value::opengl_es); }
        [[nodiscard]] static constexpr Code vulkan() noexcept { return Code(Value::vulkan); }
        [[nodiscard]] static constexpr Code primary_pointer() noexcept { return Code(Value::primary_pointer); }
        [[nodiscard]] static constexpr Code keyboard() noexcept { return Code(Value::keyboard); }
        [[nodiscard]] static constexpr Code text_input() noexcept { return Code(Value::text_input); }
        [[nodiscard]] static constexpr Code mouse() noexcept { return Code(Value::mouse); }
        [[nodiscard]] static constexpr Code gamepad() noexcept { return Code(Value::gamepad); }
        [[nodiscard]] static constexpr Code haptics() noexcept { return Code(Value::haptics); }
        [[nodiscard]] static constexpr Code audio_playback() noexcept { return Code(Value::audio_playback); }
        [[nodiscard]] static constexpr Code audio_capture() noexcept { return Code(Value::audio_capture); }
        [[nodiscard]] static constexpr Code sensors() noexcept { return Code(Value::sensors); }
        [[nodiscard]] static constexpr Code camera() noexcept { return Code(Value::camera); }
        [[nodiscard]] static constexpr Code clipboard() noexcept { return Code(Value::clipboard); }
        [[nodiscard]] static constexpr Code file_dialogs() noexcept { return Code(Value::file_dialogs); }
        [[nodiscard]] static constexpr Code permissions() noexcept { return Code(Value::permissions); }
        [[clang::always_inline]] friend inline constexpr bool operator==(Code, Code) noexcept = default;

    private:
        friend struct detail::CapabilityAccess;
        enum class Value {
            activity_lifecycle, software_window, native_window, opengl_es, vulkan, primary_pointer, keyboard, text_input, mouse, gamepad, haptics, audio_playback, audio_capture, sensors, camera, clipboard, file_dialogs, permissions, count,
        };
        explicit constexpr Code(Value value) noexcept : value_(value) {}
        Value value_;
    };
};

template<class Domain>
using Capability = typename CapabilityCodes<Domain>::Code;

namespace detail {
struct CapabilityAccess final {
    template<class Code>
    [[nodiscard]] [[clang::always_inline]] static inline constexpr auto ordinal(Code code) noexcept {
        return std::to_underlying(code.value_);
    }
    template<class Code>
    [[nodiscard]] static constexpr std::size_t count() noexcept {
        return static_cast<std::size_t>(Code::Value::count);
    }
};
} // namespace detail

template<class Domain>
class Capabilities {
public:
    constexpr Capabilities() noexcept = default;
    constexpr Capabilities(std::initializer_list<Capability<Domain>> supported) noexcept {
        for (const auto capability : supported) set(capability);
    }

    [[nodiscard]] [[clang::always_inline]] inline constexpr bool supports(Capability<Domain> capability) const noexcept {
        const auto index = static_cast<std::uint64_t>(detail::CapabilityAccess::ordinal(capability));
        return index < detail::CapabilityAccess::count<Capability<Domain>>() &&
               (bits_ & (std::uint64_t{1} << index)) != 0;
    }

    [[clang::always_inline]] inline constexpr void set(Capability<Domain> capability, bool supported = true) noexcept {
        const auto index = static_cast<std::uint64_t>(detail::CapabilityAccess::ordinal(capability));
        if (index < detail::CapabilityAccess::count<Capability<Domain>>()) {
            const auto mask = std::uint64_t{1} << index;
            bits_ = supported ? bits_ | mask : bits_ & ~mask;
        }
    }

    [[clang::always_inline]] friend inline bool operator==(Capabilities, Capabilities) noexcept = default;

private:
    friend struct detail::CapabilityStorageAccess;
    static_assert(detail::CapabilityAccess::count<Capability<Domain>>() <= 64);
    std::uint64_t bits_ = 0;
};

namespace detail {
struct CapabilityStorageAccess final {
    template<class ToDomain, class FromDomain>
    [[nodiscard]] [[clang::always_inline]] static inline constexpr Capabilities<ToDomain> translate(
        Capabilities<FromDomain> source) noexcept {
        Capabilities<ToDomain> result;
        result.bits_ = source.bits_;
        return result;
    }
};
} // namespace detail

template<class FromDomain, class ToDomain>
[[nodiscard]] consteval bool capabilities_correspond() noexcept {
    using From = Capability<FromDomain>;
    using To = Capability<ToDomain>;
    if constexpr (!std::is_same_v<decltype(detail::CapabilityAccess::ordinal(From::activity_lifecycle())),
                                  decltype(detail::CapabilityAccess::ordinal(To::activity_lifecycle()))>) {
        return false;
    }
    constexpr std::array from{From::activity_lifecycle(), From::software_window(),
        From::native_window(), From::opengl_es(), From::vulkan(), From::primary_pointer(),
        From::keyboard(), From::text_input(), From::mouse(), From::gamepad(), From::haptics(),
        From::audio_playback(), From::audio_capture(), From::sensors(), From::camera(),
        From::clipboard(), From::file_dialogs(), From::permissions()};
    constexpr std::array to{To::activity_lifecycle(), To::software_window(),
        To::native_window(), To::opengl_es(), To::vulkan(), To::primary_pointer(),
        To::keyboard(), To::text_input(), To::mouse(), To::gamepad(), To::haptics(),
        To::audio_playback(), To::audio_capture(), To::sensors(), To::camera(),
        To::clipboard(), To::file_dialogs(), To::permissions()};
    if (from.size() != detail::CapabilityAccess::count<From>() ||
        to.size() != detail::CapabilityAccess::count<To>() ||
        from.size() != to.size()) return false;
    for (std::size_t index = 0; index < from.size(); ++index) {
        if (detail::CapabilityAccess::ordinal(from[index]) != detail::CapabilityAccess::ordinal(to[index])) return false;
    }
    return true;
}

template<class ToDomain, class FromDomain>
[[nodiscard]] [[clang::always_inline]] inline constexpr Capabilities<ToDomain> map_capabilities(
    Capabilities<FromDomain> capabilities) noexcept {
    static_assert(capabilities_correspond<FromDomain, ToDomain>());
    return detail::CapabilityStorageAccess::translate<ToDomain>(capabilities);
}

} // namespace jl::semantic
