#pragma once

#include <javaless/core/build.hpp>

#include <compare>
#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

namespace jl {

// Prefer a public static constexpr bool enable_resource_ref on the owner.
// Existing explicit specializations remain supported during migration.
// Opt-in is an audit promise: the token constructor copies only a native
// resource identity, without allocation, retain, release, or ownership moves.
template<class T>
inline constexpr bool enable_resource_ref = []() noexcept {
    if constexpr (requires { T::enable_resource_ref; }) {
        return static_cast<bool>(T::enable_resource_ref);
    } else {
        return false;
    }
}();

template<class T>
class ref;

template<class T>
class borrowed;

namespace detail {
// Compatibility for owners predating borrowed<T>. New owners need no friends.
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
// requirements, including the public noexcept token constructor for new owners.
// Legacy external opt-ins retain their private constructor check inside ref,
// where their existing friendship permits it.
// A generic frontend opts in only when its backend meets this contract; all
// other backend choices retain the ordinary, genuine-reference storage path.
// The representation checks cannot prove the semantic opt-in promise.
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
    detail::resource_ref_abi<std::remove_cv_t<T>> &&
    (!requires { std::remove_cv_t<T>::enable_resource_ref; } ||
     std::is_nothrow_constructible_v<std::remove_cv_t<T>, borrowed<std::remove_cv_t<T>>>);

// Construction capability issued only by ref, or for an eligible nested member
// by another token. An owner exposes Owner(borrowed<Owner>) noexcept and reads
// its private identity as source(&Owner::identity_). A nested owner receives
// borrowed<Member>, never a naked owning Member, so its own constructor applies
// the same protocol. No frontend/backend friendship or public borrow factory
// is needed. Tokens must not escape their constructor or be stored by an owner.
template<class T>
class [[clang::trivial_abi]] borrowed final {
    static_assert(std::is_class_v<T> && std::is_same_v<T, std::remove_cv_t<T>>);

public:
    // Deliberately nontrivial: a public bit_cast must not mint a token.
    [[clang::always_inline]] constexpr borrowed(const borrowed& other) noexcept
        : owner_(other.owner_) {}

    borrowed& operator=(const borrowed&) noexcept = delete;

    template<class Member>
        requires ((std::is_pointer_v<Member> || std::is_integral_v<Member>) &&
                  !std::is_volatile_v<Member> && sizeof(Member) <= sizeof(void*))
    [[nodiscard]] [[clang::always_inline]] constexpr auto operator()(Member T::* member) const noexcept {
        return owner_.*member;
    }

    template<class Member>
        requires ResourceReferenceOwner<Member>
    [[nodiscard]] [[clang::always_inline]] constexpr auto operator()(Member T::* member) const noexcept {
        return borrowed<std::remove_cv_t<Member>>(owner_.*member);
    }

private:
    template<class> friend class ref;
    template<class> friend class borrowed;

    [[clang::always_inline]] explicit constexpr borrowed(const T& owner) noexcept : owner_(owner) {}

    const T& owner_;
};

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

// Opted-in native owners instead store a real, token-constructed T facade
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
    ref(U& owner) noexcept : ref(borrowed<Owner>(owner)) {}
    ref(T&&) noexcept = delete;

    ref(const ref& other) noexcept : ref(borrowed<Owner>(other.member_)) {}
    ref(ref&& other) noexcept : ref(static_cast<const ref&>(other)) {}

    template<class U>
        requires (std::is_same_v<std::remove_const_t<U>, Owner> &&
                  std::is_convertible_v<U*, T*>)
    ref(const ref<U>& other) noexcept : ref(borrowed<Owner>(other.get())) {}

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
    explicit ref(borrowed<Owner> source) noexcept
        requires std::is_constructible_v<Owner, borrowed<Owner>>
        : member_(source) {
        static_assert(std::is_nothrow_constructible_v<Owner, borrowed<Owner>>,
                      "A resource borrowing constructor must be noexcept");
    }

    explicit ref(borrowed<Owner> source) noexcept
        requires (!std::is_constructible_v<Owner, borrowed<Owner>>)
        : member_(detail::BorrowedReferenceTag{}, source.owner_) {
        static_assert(noexcept(Owner(detail::BorrowedReferenceTag{}, source.owner_)),
                      "A legacy resource borrowing constructor must be noexcept");
    }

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
