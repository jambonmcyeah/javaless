#pragma once

#include <javaless/core/build.hpp>

#include <array>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <string>
#include <type_traits>
#include <utility>

namespace javaless::semantic {

// Domain tags generate different C++ types from one semantic definition. The
// implicit enum ordinals are an implementation detail, not a numeric SDK ABI.
template<class Provider>
struct FrontendDomain {};

template<class Domain>
inline constexpr bool is_frontend_domain = false;

template<class Provider>
inline constexpr bool is_frontend_domain<FrontendDomain<Provider>> = true;

template<class Domain>
struct ErrorCodes {
    enum class Code : int {
        invalid_argument,
        invalid_state,
        not_supported,
        permission_denied,
        platform_error,
        count,
    };

    inline static constexpr std::array members{
        Code::invalid_argument, Code::invalid_state, Code::not_supported,
        Code::permission_denied, Code::platform_error,
    };
};

template<class Domain>
using ErrorCode = typename ErrorCodes<Domain>::Code;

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
    if constexpr (!std::is_same_v<std::underlying_type_t<From>, std::underlying_type_t<To>>) {
        return false;
    }
    // Compare fixed semantic names, not an overridable ordinal-only member list.
    constexpr std::array from{From::invalid_argument, From::invalid_state,
        From::not_supported, From::permission_denied, From::platform_error};
    constexpr std::array to{To::invalid_argument, To::invalid_state,
        To::not_supported, To::permission_denied, To::platform_error};
    if (from.size() != static_cast<std::size_t>(ErrorCode<FromDomain>::count) ||
        to.size() != static_cast<std::size_t>(ErrorCode<ToDomain>::count) ||
        from.size() != to.size()) return false;
    for (std::size_t index = 0; index < from.size(); ++index) {
        if (std::to_underlying(from[index]) != std::to_underlying(to[index])) return false;
    }
    return true;
}

template<class ToDomain, class FromDomain>
[[nodiscard]] constexpr Error<ToDomain> map_error(Error<FromDomain> error) noexcept {
    static_assert(error_codes_correspond<FromDomain, ToDomain>());
    return {static_cast<ErrorCode<ToDomain>>(error.code),
            std::move(error.message), error.native_code};
}

template<class ToDomain, class FromDomain>
[[nodiscard]] constexpr Status<ToDomain> map_status(Status<FromDomain> status) noexcept {
    if (status) return {};
    return std::unexpected(map_error<ToDomain>(std::move(status.error())));
}

template<class Domain>
struct Extent {
    std::int32_t width;
    std::int32_t height;
    friend bool operator==(Extent, Extent) noexcept = default;
};

template<class ToDomain, class FromDomain>
[[nodiscard]] constexpr Extent<ToDomain> map_extent(Extent<FromDomain> extent) noexcept {
    return {extent.width, extent.height};
}

template<class Domain>
struct CapabilityCodes {
    enum class Code {
        activity_lifecycle,
        software_window,
        native_window,
        opengl_es,
        vulkan,
        primary_pointer,
        keyboard,
        text_input,
        mouse,
        gamepad,
        haptics,
        audio_playback,
        audio_capture,
        sensors,
        camera,
        clipboard,
        file_dialogs,
        permissions,
        count,
    };

    inline static constexpr std::array members{
        Code::activity_lifecycle, Code::software_window, Code::native_window,
        Code::opengl_es, Code::vulkan, Code::primary_pointer, Code::keyboard,
        Code::text_input, Code::mouse, Code::gamepad, Code::haptics,
        Code::audio_playback, Code::audio_capture, Code::sensors, Code::camera,
        Code::clipboard, Code::file_dialogs, Code::permissions,
    };
};

template<class Domain>
using Capability = typename CapabilityCodes<Domain>::Code;

template<class Domain>
class Capabilities {
public:
    constexpr Capabilities() noexcept = default;
    constexpr Capabilities(std::initializer_list<Capability<Domain>> supported) noexcept {
        for (const auto capability : supported) set(capability);
    }

    [[nodiscard]] constexpr bool supports(Capability<Domain> capability) const noexcept {
        const auto index = static_cast<std::uint64_t>(capability);
        return index < static_cast<std::uint64_t>(Capability<Domain>::count) &&
               (bits_ & (std::uint64_t{1} << index)) != 0;
    }

    constexpr void set(Capability<Domain> capability, bool supported = true) noexcept {
        const auto index = static_cast<std::uint64_t>(capability);
        if (index < static_cast<std::uint64_t>(Capability<Domain>::count)) {
            const auto mask = std::uint64_t{1} << index;
            bits_ = supported ? bits_ | mask : bits_ & ~mask;
        }
    }

    [[nodiscard]] constexpr std::uint64_t bits() const noexcept { return bits_; }
    [[nodiscard]] static constexpr Capabilities from_bits(std::uint64_t bits) noexcept {
        Capabilities result;
        result.bits_ = bits;
        return result;
    }

    friend bool operator==(Capabilities, Capabilities) noexcept = default;

private:
    static_assert(static_cast<std::uint64_t>(Capability<Domain>::count) <= 64);
    std::uint64_t bits_ = 0;
};

template<class FromDomain, class ToDomain>
[[nodiscard]] consteval bool capabilities_correspond() noexcept {
    using From = Capability<FromDomain>;
    using To = Capability<ToDomain>;
    if constexpr (!std::is_same_v<std::underlying_type_t<From>, std::underlying_type_t<To>>) {
        return false;
    }
    constexpr std::array from{From::activity_lifecycle, From::software_window,
        From::native_window, From::opengl_es, From::vulkan, From::primary_pointer,
        From::keyboard, From::text_input, From::mouse, From::gamepad, From::haptics,
        From::audio_playback, From::audio_capture, From::sensors, From::camera,
        From::clipboard, From::file_dialogs, From::permissions};
    constexpr std::array to{To::activity_lifecycle, To::software_window,
        To::native_window, To::opengl_es, To::vulkan, To::primary_pointer,
        To::keyboard, To::text_input, To::mouse, To::gamepad, To::haptics,
        To::audio_playback, To::audio_capture, To::sensors, To::camera,
        To::clipboard, To::file_dialogs, To::permissions};
    if (from.size() != static_cast<std::size_t>(Capability<FromDomain>::count) ||
        to.size() != static_cast<std::size_t>(Capability<ToDomain>::count) ||
        from.size() != to.size()) return false;
    for (std::size_t index = 0; index < from.size(); ++index) {
        if (std::to_underlying(from[index]) != std::to_underlying(to[index])) return false;
    }
    return true;
}

template<class ToDomain, class FromDomain>
[[nodiscard]] constexpr Capabilities<ToDomain> map_capabilities(
    Capabilities<FromDomain> capabilities) noexcept {
    static_assert(capabilities_correspond<FromDomain, ToDomain>());
    return Capabilities<ToDomain>::from_bits(capabilities.bits());
}

} // namespace javaless::semantic
