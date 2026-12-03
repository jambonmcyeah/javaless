#pragma once

#include <javaless/core/build.hpp>

#include <cstdint>
#include <expected>
#include <initializer_list>
#include <string>

namespace jl::semantic {

// Concrete backend values shared by implementations that use these meanings.
// Components can intentionally export these exact types to their frontends.
class [[clang::trivial_abi]] ErrorCode final {
public:
    [[nodiscard]] static constexpr ErrorCode invalid_argument() noexcept { return ErrorCode(Value::invalid_argument); }
    [[nodiscard]] static constexpr ErrorCode invalid_state() noexcept { return ErrorCode(Value::invalid_state); }
    [[nodiscard]] static constexpr ErrorCode not_supported() noexcept { return ErrorCode(Value::not_supported); }
    [[nodiscard]] static constexpr ErrorCode permission_denied() noexcept { return ErrorCode(Value::permission_denied); }
    [[nodiscard]] static constexpr ErrorCode platform_error() noexcept { return ErrorCode(Value::platform_error); }
    [[clang::always_inline]] friend inline constexpr bool operator==(ErrorCode, ErrorCode) noexcept = default;

private:
    enum class Value { invalid_argument, invalid_state, not_supported, permission_denied, platform_error };
    explicit constexpr ErrorCode(Value value) noexcept : value_(value) {}
    Value value_;
};

// CodeValue is the stored value, not a nominal tag. A component can use another
// compatible code class and intentionally export the resulting payload type.
template<class CodeValue = ErrorCode>
struct Error {
    using Code = CodeValue;
    Code code;
    std::string message;
    int native_code = 0;
};

template<class Value, class ErrorValue = Error<>>
using Result = std::expected<Value, ErrorValue>;

template<class ErrorValue = Error<>>
using Status = Result<void, ErrorValue>;

struct Extent {
    std::int32_t width;
    std::int32_t height;
    [[clang::always_inline]] friend inline constexpr bool operator==(Extent, Extent) noexcept = default;
};

class [[clang::trivial_abi]] Capability final {
public:
    [[nodiscard]] static constexpr Capability activity_lifecycle() noexcept { return Capability(Value::activity_lifecycle); }
    [[nodiscard]] static constexpr Capability software_window() noexcept { return Capability(Value::software_window); }
    [[nodiscard]] static constexpr Capability native_window() noexcept { return Capability(Value::native_window); }
    [[nodiscard]] static constexpr Capability opengl_es() noexcept { return Capability(Value::opengl_es); }
    [[nodiscard]] static constexpr Capability vulkan() noexcept { return Capability(Value::vulkan); }
    [[nodiscard]] static constexpr Capability primary_pointer() noexcept { return Capability(Value::primary_pointer); }
    [[nodiscard]] static constexpr Capability keyboard() noexcept { return Capability(Value::keyboard); }
    [[nodiscard]] static constexpr Capability text_input() noexcept { return Capability(Value::text_input); }
    [[nodiscard]] static constexpr Capability mouse() noexcept { return Capability(Value::mouse); }
    [[nodiscard]] static constexpr Capability gamepad() noexcept { return Capability(Value::gamepad); }
    [[nodiscard]] static constexpr Capability haptics() noexcept { return Capability(Value::haptics); }
    [[nodiscard]] static constexpr Capability audio_playback() noexcept { return Capability(Value::audio_playback); }
    [[nodiscard]] static constexpr Capability audio_capture() noexcept { return Capability(Value::audio_capture); }
    [[nodiscard]] static constexpr Capability sensors() noexcept { return Capability(Value::sensors); }
    [[nodiscard]] static constexpr Capability camera() noexcept { return Capability(Value::camera); }
    [[nodiscard]] static constexpr Capability clipboard() noexcept { return Capability(Value::clipboard); }
    [[nodiscard]] static constexpr Capability file_dialogs() noexcept { return Capability(Value::file_dialogs); }
    [[nodiscard]] static constexpr Capability permissions() noexcept { return Capability(Value::permissions); }
    [[clang::always_inline]] friend inline constexpr bool operator==(Capability, Capability) noexcept = default;

private:
    friend class Capabilities;
    enum class Value {
        activity_lifecycle, software_window, native_window, opengl_es, vulkan, primary_pointer, keyboard, text_input, mouse, gamepad, haptics, audio_playback, audio_capture, sensors, camera, clipboard, file_dialogs, permissions, count,
    };
    explicit constexpr Capability(Value value) noexcept : value_(value) {}
    Value value_;
};

class Capabilities {
public:
    using Capability = semantic::Capability;
    constexpr Capabilities() noexcept = default;
    constexpr Capabilities(std::initializer_list<Capability> supported) noexcept {
        for (const auto capability : supported) set(capability);
    }
    [[nodiscard]] [[clang::always_inline]] inline constexpr bool supports(Capability capability) const noexcept {
        return (bits_ & mask(capability)) != 0;
    }
    [[clang::always_inline]] inline constexpr void set(Capability capability, bool supported = true) noexcept {
        const auto bit = mask(capability);
        bits_ = supported ? bits_ | bit : bits_ & ~bit;
    }
    [[clang::always_inline]] friend inline constexpr bool operator==(Capabilities, Capabilities) noexcept = default;

private:
    static_assert(static_cast<unsigned>(Capability::Value::count) <= 64);
    [[nodiscard]] [[clang::always_inline]] static inline constexpr std::uint64_t mask(Capability capability) noexcept {
        return std::uint64_t{1} << static_cast<unsigned>(capability.value_);
    }
    std::uint64_t bits_ = 0;
};

} // namespace jl::semantic
