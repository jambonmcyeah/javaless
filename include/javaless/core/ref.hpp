#pragma once

#include <javaless/core/build.hpp>

#include <compare>
#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

namespace jl {

// Specialize for an unqualified resource-owner type before instantiating ref.
// The owner must friend template<class> class ref and provide a private
// noexcept constructor (detail::BorrowedReferenceTag, const Owner&) that copies
// only the native resource identity: no retain, allocation, or ownership move.
// This is an audited opt-in for a standard-layout, move-only, at-most-one-word
// native identity wrapper, annotated [[clang::trivial_abi]]. Larger/composite
// owners retain ordinary T& storage. The trait cannot prove constructor intent.
template<class T>
inline constexpr bool enable_resource_ref = false;

template<class T>
class ref;

namespace detail {
struct BorrowedReferenceTag {};

template<class T>
inline constexpr bool is_ref = false;
template<class T>
inline constexpr bool is_ref<ref<T>> = true;

template<class T>
inline constexpr bool resource_ref_abi =
    __is_trivially_relocatable(T);
} // namespace detail

// The declared borrowing contract plus mechanically checkable representation
// requirements. Opt-in is an audit promise: the private borrowed constructor
// creates a genuine non-owning facade without allocation/retain/release, and
// ref checks that constructor is noexcept when constructing it. A frontend may
// contain an eligible backend owner by value; annotate both layers and let the
// backend friend that named frontend so its private constructor can initialize
// the nested borrowed member directly. Never expose a borrowed-owner factory.
template<class T>
concept ResourceReferenceOwner =
    enable_resource_ref<std::remove_cv_t<T>> && !std::is_volatile_v<T> &&
    std::is_class_v<std::remove_cv_t<T>> &&
    std::is_standard_layout_v<std::remove_cv_t<T>> &&
    sizeof(std::remove_cv_t<T>) <= sizeof(void*) &&
    alignof(std::remove_cv_t<T>) <= alignof(void*) &&
    !std::is_copy_constructible_v<std::remove_cv_t<T>> &&
    std::is_nothrow_move_constructible_v<std::remove_cv_t<T>> &&
    std::is_nothrow_destructible_v<std::remove_cv_t<T>> &&
    detail::resource_ref_abi<std::remove_cv_t<T>>;

// Non-null borrowed object reference. Ordinary objects store a real T&: copies
// preserve the binding, and assignment writes through instead of rebinding.
// The object must outlive every use. Temporaries cannot initialize a borrow;
// copying a temporary ref is safe only while its original object remains alive.
//
// Use -> or get() for members: C++ cannot forward dot syntax or make template
// argument deduction treat ref<T> as T. get() is the explicit escape for those
// cases. Implicit T& conversion supplies ordinary reference/built-in operators;
// call, index, equality and three-way comparisons also forward directly.
// Unexpected exceptions from an underlying operation terminate at noexcept.
template<class T>
class [[clang::trivial_abi]] ref {
    static_assert(!std::is_reference_v<T> && !std::is_void_v<T>);

public:
    template<class U>
        requires std::is_convertible_v<U*, T*>
    constexpr ref(U& object) noexcept : object_(object) {}
    ref(T&&) noexcept = delete;

    constexpr ref(const ref&) noexcept = default;
    constexpr ref(ref&&) noexcept = default;

    template<class U>
        requires (!enable_resource_ref<std::remove_cv_t<U>> &&
                  std::is_convertible_v<U*, T*>)
    constexpr ref(const ref<U>& other) noexcept : object_(other.get()) {}

    constexpr ref& operator=(const ref& other) noexcept
        requires requires(T& left, T& right) { left = right; }
    {
        object_ = other.get();
        return *this;
    }

    template<class U>
        requires requires(T& left, const ref<U>& right) { left = right.get(); }
    constexpr ref& operator=(const ref<U>& other) noexcept {
        object_ = other.get();
        return *this;
    }

    template<class U>
        requires (!detail::is_ref<std::remove_cvref_t<U>> &&
                  requires(T& left, U&& right) { left = std::forward<U>(right); })
    constexpr ref& operator=(U&& value) noexcept {
        object_ = std::forward<U>(value);
        return *this;
    }

    [[nodiscard]] [[clang::always_inline]] inline constexpr T& get() const noexcept { return object_; }
    [[nodiscard]] [[clang::always_inline]] inline constexpr T& operator*() const noexcept { return object_; }
    [[nodiscard]] [[clang::always_inline]] inline constexpr T* operator->() const noexcept { return std::addressof(object_); }
    [[nodiscard]] [[clang::always_inline]] inline constexpr operator T&() const noexcept { return object_; }

    template<class... Args>
        requires requires(T& target, Args&&... args) { target(std::forward<Args>(args)...); }
    [[clang::always_inline]] inline constexpr decltype(auto) operator()(Args&&... args) const noexcept {
        return object_(std::forward<Args>(args)...);
    }

    template<class... Index>
        requires requires(T& target, Index&&... index) { target[std::forward<Index>(index)...]; }
    [[clang::always_inline]] inline constexpr decltype(auto) operator[](Index&&... index) const noexcept {
        return object_[std::forward<Index>(index)...];
    }

private:
    T& object_;
};

// Opted-in native owners instead store a real, privately constructed T facade
// inside a union. This removes the pointer-to-owner indirection while leaving
// the resource owned elsewhere. The facade's destructor is never invoked.
// Copies/moves create another borrow; assignment is deleted, so no borrowed
// value silently rebinds or replaces an owning facade. Access is const-only:
// moving out, release(), and other non-const owner operations are unavailable.
// A const native operation may still mutate the resource under its own API.
// References/pointers to this facade last only as long as this ref value;
// the separate actual owner must keep the native resource alive throughout.
template<class T>
    requires enable_resource_ref<std::remove_cv_t<T>>
class [[clang::trivial_abi]] ref<T> {
    static_assert(std::is_class_v<T> && !std::is_volatile_v<T>);
    using Owner = std::remove_const_t<T>;
    static_assert(ResourceReferenceOwner<T>,
                  "Resource ref requires an audited single-word move-only owner with effective trivial ABI");

public:
    template<class U>
        requires std::is_convertible_v<U*, T*>
    ref(U& owner) noexcept : member_(detail::BorrowedReferenceTag{}, owner) {
        static_assert(noexcept(Owner(detail::BorrowedReferenceTag{}, owner)));
    }
    ref(T&&) noexcept = delete;

    ref(const ref& other) noexcept : member_(detail::BorrowedReferenceTag{}, other.member_) {
        static_assert(noexcept(Owner(detail::BorrowedReferenceTag{}, other.member_)));
    }
    ref(ref&& other) noexcept : ref(static_cast<const ref&>(other)) {}

    template<class U>
        requires (std::is_same_v<std::remove_const_t<U>, Owner> &&
                  std::is_convertible_v<U*, T*>)
    ref(const ref<U>& other) noexcept : member_(detail::BorrowedReferenceTag{}, other.get()) {
        static_assert(noexcept(Owner(detail::BorrowedReferenceTag{}, other.get())));
    }

    ref& operator=(const ref&) noexcept = delete;
    ref& operator=(ref&&) noexcept = delete;
    ~ref() noexcept {}

    [[nodiscard]] [[clang::always_inline]] inline const Owner& get() const noexcept { return member_; }
    [[nodiscard]] [[clang::always_inline]] inline const Owner& operator*() const noexcept { return member_; }
    [[nodiscard]] [[clang::always_inline]] inline const Owner* operator->() const noexcept { return std::addressof(member_); }
    [[nodiscard]] [[clang::always_inline]] inline operator const Owner&() const & noexcept { return member_; }
    // An implicit reference into a temporary facade would dangle immediately.
    operator const Owner&() const && noexcept = delete;

    template<class... Args>
        requires requires(const Owner& target, Args&&... args) { target(std::forward<Args>(args)...); }
    [[clang::always_inline]] inline decltype(auto) operator()(Args&&... args) const noexcept {
        return member_(std::forward<Args>(args)...);
    }

    template<class... Index>
        requires requires(const Owner& target, Index&&... index) { target[std::forward<Index>(index)...]; }
    [[clang::always_inline]] inline decltype(auto) operator[](Index&&... index) const noexcept {
        return member_[std::forward<Index>(index)...];
    }

private:
    union {
        Owner member_;
    };
};

template<class T>
ref(T&) -> ref<T>;
template<class T>
ref(ref<T>) -> ref<T>;

template<class T, class U>
    requires requires(const ref<T>& left, const ref<U>& right) {
        { left.get() == right.get() } -> std::convertible_to<bool>;
    }
[[nodiscard]] [[clang::always_inline]] inline constexpr bool operator==(const ref<T>& left, const ref<U>& right) noexcept {
    return left.get() == right.get();
}

template<class T, class U>
    requires (!detail::is_ref<std::remove_cvref_t<U>> &&
              requires(const ref<T>& left, const U& right) {
                  { left.get() == right } -> std::convertible_to<bool>;
              })
[[nodiscard]] [[clang::always_inline]] inline constexpr bool operator==(const ref<T>& left, const U& right) noexcept {
    return left.get() == right;
}

template<class T, class U>
    requires requires(const ref<T>& left, const ref<U>& right) { left.get() <=> right.get(); }
[[nodiscard]] [[clang::always_inline]] inline constexpr auto operator<=>(const ref<T>& left, const ref<U>& right) noexcept {
    return left.get() <=> right.get();
}

template<class T, class U>
    requires (!detail::is_ref<std::remove_cvref_t<U>> &&
              requires(const ref<T>& left, const U& right) { left.get() <=> right; })
[[nodiscard]] [[clang::always_inline]] inline constexpr auto operator<=>(const ref<T>& left, const U& right) noexcept {
    return left.get() <=> right;
}

} // namespace jl
