#pragma once

#include <javaless/core/build.hpp>

#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

namespace jl {

// Copying a reference view copies identity only. The semantic requirements not
// expressible here are an empty default value and empty-safe release().
template<class T>
concept Reference = std::is_object_v<T> && !std::is_const_v<T> &&
    !std::is_volatile_v<T> && requires { sizeof(T); } &&
    std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T> &&
    std::is_nothrow_default_constructible_v<T> &&
    std::is_nothrow_copy_constructible_v<T> &&
    std::is_nothrow_copy_assignable_v<T> &&
    std::is_nothrow_move_constructible_v<T> &&
    std::is_nothrow_move_assignable_v<T> &&
    requires(T& value) {
        { value.release() } noexcept -> std::same_as<void>;
    };

namespace detail {

template<class T>
concept OwnedCopy = requires(T& destination, T& source) {
    { destination.copy(source) } noexcept -> std::same_as<void>;
};

template<class T>
concept OwnedCopyAssign = requires(T& destination, T& source) {
    { destination.copy_assign(source) } noexcept -> std::same_as<void>;
};

} // namespace detail

// Keep the primary template unconstrained: a view must be able to declare a
// factory returning expected<owned<Self>, Error> before Self is complete.
// Operations validate Reference<T> when their bodies are instantiated.
template<class T>
class [[clang::trivial_abi]] owned {
public:
    [[clang::always_inline]]
    constexpr owned() noexcept {
        static_assert(Reference<T>, "owned<T> requires an empty-safe reference view");
    }

    [[nodiscard, clang::always_inline]]
    static constexpr owned adopt(T value) noexcept {
        return owned(value, AdoptTag{});
    }

    [[clang::always_inline]]
    constexpr owned(owned&& other) noexcept : value_(other.detach()) {
        static_assert(Reference<T>, "owned<T> requires an empty-safe reference view");
    }

    [[clang::always_inline]]
    constexpr owned& operator=(owned&& other) noexcept {
        if (this != &other) {
            T previous = std::exchange(value_, other.detach());
            previous.release();
        }
        return *this;
    }

    [[clang::always_inline]]
    constexpr owned(const owned& other) noexcept
        requires detail::OwnedCopy<T>
    {
        static_assert(Reference<T>, "owned<T> requires an empty-safe reference view");
        T source = other.value_;
        value_.copy(source);
    }

    constexpr owned(const owned&) noexcept
        requires(!detail::OwnedCopy<T>) = delete;

    [[clang::always_inline]]
    constexpr owned& operator=(const owned& other) noexcept
        requires detail::OwnedCopyAssign<T>
    {
        static_assert(Reference<T>, "owned<T> requires an empty-safe reference view");
        if (this != &other) {
            T source = other.value_;
            value_.copy_assign(source);
        }
        return *this;
    }

    constexpr owned& operator=(const owned&) noexcept
        requires(!detail::OwnedCopyAssign<T>) = delete;

    [[clang::always_inline]]
    constexpr ~owned() noexcept { reset(); }

    [[nodiscard, clang::always_inline]]
    constexpr T get() const & noexcept {
        static_assert(Reference<T>, "owned<T> requires an empty-safe reference view");
        return value_;
    }

    T get() && noexcept = delete;
    T get() const && noexcept = delete;

    [[nodiscard, clang::always_inline]]
    constexpr operator T() const & noexcept { return get(); }

    operator T() && noexcept = delete;
    operator T() const && noexcept = delete;

    [[nodiscard, clang::always_inline]]
    constexpr const T* operator->() const & noexcept { return std::addressof(value_); }

    const T* operator->() && noexcept = delete;
    const T* operator->() const && noexcept = delete;

    [[nodiscard, clang::always_inline]]
    constexpr T detach() noexcept {
        static_assert(Reference<T>, "owned<T> requires an empty-safe reference view");
        return std::exchange(value_, T{});
    }

    [[clang::always_inline]]
    constexpr void reset() noexcept {
        T previous = detach();
        previous.release();
    }

private:
    struct AdoptTag {};

    [[clang::always_inline]]
    constexpr owned(T value, AdoptTag) noexcept : value_(value) {
        static_assert(Reference<T>, "owned<T> requires an empty-safe reference view");
    }

    T value_{};
};

} // namespace jl
