#pragma once

#include <core/build.hpp>

#include <concepts>
#include <string>
#include <type_traits>

namespace backend::contracts {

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

} // namespace backend::contracts
