#pragma once

#include <javaless/core/semantic.hpp>

#include <concepts>
#include <cstdint>
#include <string>
#include <type_traits>

namespace jl::backend {

namespace detail {
template<class Code, class Integer>
concept IntegerAccessible = std::is_constructible_v<Code, Integer> ||
    requires(Code value) { static_cast<Integer>(value); };

template<class Code, class... Integers>
inline constexpr bool has_integer_access = (IntegerAccessible<Code, Integers> || ...);
} // namespace detail

// The contract checks usable factory/equality expressions, not whether their
// declarations use constexpr. Runtime factories are valid; raw code integers
// and default-created invalid codes are not part of the public API.
template<class Code>
concept ClosedCode = std::is_class_v<Code> && requires { sizeof(Code); } &&
    !std::is_default_constructible_v<Code> &&
    std::is_nothrow_copy_constructible_v<Code> &&
    std::is_nothrow_move_constructible_v<Code> &&
    std::is_nothrow_copy_assignable_v<Code> &&
    std::is_nothrow_move_assignable_v<Code> &&
    std::is_nothrow_destructible_v<Code> &&
    !detail::has_integer_access<Code, bool, char, signed char, unsigned char,
        wchar_t, char8_t, char16_t, char32_t, short, unsigned short, int,
        unsigned int, long, unsigned long, long long, unsigned long long> &&
    requires(const Code& code) {
        { code == code } noexcept -> std::same_as<bool>;
    };

template<class Code>
concept ErrorCode = ClosedCode<Code> && requires {
    { Code::invalid_argument() } noexcept -> std::same_as<Code>;
    { Code::invalid_state() } noexcept -> std::same_as<Code>;
    { Code::not_supported() } noexcept -> std::same_as<Code>;
    { Code::permission_denied() } noexcept -> std::same_as<Code>;
    { Code::platform_error() } noexcept -> std::same_as<Code>;
};

template<class Value>
concept Error = requires(const Value& error) {
    typename Value::Code;
    requires ErrorCode<typename Value::Code>;
    { error.code } -> std::same_as<const typename Value::Code&>;
    { error.message } -> std::same_as<const std::string&>;
    { error.native_code } -> std::same_as<const int&>;
};

template<class Value>
concept Extent = requires(Value& value) {
    { value.width } -> std::same_as<std::int32_t&>;
    { value.height } -> std::same_as<std::int32_t&>;
};

template<class Code>
concept Capability = ClosedCode<Code> && requires {
    { Code::activity_lifecycle() } noexcept -> std::same_as<Code>;
    { Code::software_window() } noexcept -> std::same_as<Code>;
    { Code::native_window() } noexcept -> std::same_as<Code>;
    { Code::opengl_es() } noexcept -> std::same_as<Code>;
    { Code::vulkan() } noexcept -> std::same_as<Code>;
    { Code::primary_pointer() } noexcept -> std::same_as<Code>;
    { Code::keyboard() } noexcept -> std::same_as<Code>;
    { Code::text_input() } noexcept -> std::same_as<Code>;
    { Code::mouse() } noexcept -> std::same_as<Code>;
    { Code::gamepad() } noexcept -> std::same_as<Code>;
    { Code::haptics() } noexcept -> std::same_as<Code>;
    { Code::audio_playback() } noexcept -> std::same_as<Code>;
    { Code::audio_capture() } noexcept -> std::same_as<Code>;
    { Code::sensors() } noexcept -> std::same_as<Code>;
    { Code::camera() } noexcept -> std::same_as<Code>;
    { Code::clipboard() } noexcept -> std::same_as<Code>;
    { Code::file_dialogs() } noexcept -> std::same_as<Code>;
    { Code::permissions() } noexcept -> std::same_as<Code>;
};

template<class Value>
concept Capabilities = requires(Value& value, const Value& constant,
                                typename Value::Capability capability) {
    requires Capability<typename Value::Capability>;
    { constant.supports(capability) } noexcept -> std::same_as<bool>;
    { value.set(capability, true) } noexcept -> std::same_as<void>;
};

} // namespace jl::backend
