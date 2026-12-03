#pragma once

#include <javaless/core/build.hpp>
#include <javaless/core/detail/field_inspection.hpp>

#include <compare>
#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

namespace jl {

// A native identity owner opts in with `using is_resource_type = std::true_type`.
// Its sole member must be a pointer/integer identity. All eligible owners and
// transparent wrappers must default-construct empty without allocation, retain,
// acquisition, or other side effects, and use ordinary unary-address semantics.
// These are semantic requirements; layout/noexcept checks cannot prove them.
// Frontends need no marker: a single eligible owning member is inferred below.
template<class T>
concept ResourceType = requires { typename std::remove_cv_t<T>::is_resource_type; } &&
    std::same_as<typename std::remove_cv_t<T>::is_resource_type, std::true_type>;

template<class T>
class ref;

namespace detail {
template<class T>
inline constexpr bool is_ref = false;
template<class T>
inline constexpr bool is_ref<ref<T>> = true;

template<class T>
consteval bool resource_reference_owner() noexcept;

struct NativeIdentityMember {
    template<class Member>
    constexpr bool operator()(std::type_identity<Member>) const noexcept {
        return (std::is_pointer_v<Member> || std::is_integral_v<Member>) &&
            !std::is_volatile_v<Member> &&
            std::is_nothrow_assignable_v<Member&, const Member&>;
    }
};

struct NestedResourceMember {
    template<class Member>
    constexpr bool operator()(std::type_identity<Member>) const noexcept {
        return !std::is_const_v<Member> && !std::is_volatile_v<Member> &&
            resource_reference_owner<Member>();
    }
};

template<class T>
consteval bool resource_reference_owner() noexcept {
    using Owner = std::remove_cv_t<T>;
    if constexpr (std::is_volatile_v<T> || !std::is_class_v<Owner> ||
                  !requires { sizeof(Owner); }) {
        return false;
    } else if constexpr (!std::is_standard_layout_v<Owner> ||
                         sizeof(Owner) > sizeof(void*) ||
                         alignof(Owner) > alignof(void*) ||
                         std::is_copy_constructible_v<Owner> ||
                         !std::is_nothrow_default_constructible_v<Owner> ||
                         !std::is_nothrow_move_constructible_v<Owner> ||
                         !std::is_nothrow_destructible_v<Owner> ||
                         !__is_trivially_relocatable(Owner)) {
        return false;
    } else if constexpr (ResourceType<Owner>) {
        return inspection::single_field_satisfies<Owner, NativeIdentityMember>();
    } else {
        return inspection::single_field_satisfies<Owner, NestedResourceMember>();
    }
}

template<class T>
[[clang::always_inline]] void copy_resource_identity(T& target, const T& source) noexcept {
    static_assert(resource_reference_owner<T>());
    inspection::visit_single_field(target, [&source](auto& destination) noexcept {
        inspection::visit_single_field(source, [&destination](const auto& origin) noexcept {
            if constexpr (ResourceType<T>) {
                destination = origin;
            } else {
                copy_resource_identity(destination, origin);
            }
        });
    });
}
} // namespace detail

// Mechanically verified structure plus the semantic contract above. A facade
// is created as a genuine empty owner, then populated by scalar assignment
// through its owning member chain. No owner is copied, moved, retained or cast
// from raw bytes. Ordinary or unsupported backend shapes keep actual T& storage.
template<class T>
concept ResourceReferenceOwner = detail::resource_reference_owner<T>();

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
    static_assert(!ResourceType<T> || ResourceReferenceOwner<T>,
                  "A marked resource owner must satisfy the resource reference contract");

public:
    template<class U>
        requires std::is_convertible_v<U*, T*>
    constexpr ref(U& object) noexcept : object_(object) {}
    ref(T&&) noexcept = delete;

    constexpr ref(const ref&) noexcept = default;
    constexpr ref(ref&&) noexcept = default;

    template<class U>
        requires (!ResourceReferenceOwner<U> &&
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

// Eligible native owners instead store a real, default-constructed T facade
// inside a union. This removes the pointer-to-owner indirection while leaving
// the resource owned elsewhere. The facade's destructor is never invoked.
// Copies/moves create another borrow; assignment is deleted, so no borrowed
// value silently rebinds or replaces an owning facade. Access is const-only:
// moving out, release(), and other non-const owner operations are unavailable.
// A const native operation may still mutate the resource under its own API.
// References/pointers to this facade last only as long as this ref value;
// the separate actual owner must keep the native resource alive throughout.
template<ResourceReferenceOwner T>
class [[clang::trivial_abi]] ref<T> {
    static_assert(std::is_class_v<T> && !std::is_volatile_v<T>);
    using Owner = std::remove_const_t<T>;
    static_assert(ResourceReferenceOwner<T>,
                  "Resource ref requires an audited single-word move-only owner with effective trivial ABI");

public:
    template<class U>
        requires std::is_convertible_v<U*, T*>
    [[clang::always_inline]] ref(U& owner) noexcept : member_{} {
        detail::copy_resource_identity<Owner>(member_, owner);
    }
    ref(T&&) noexcept = delete;

    [[clang::always_inline]] ref(const ref& other) noexcept : member_{} {
        detail::copy_resource_identity(member_, other.member_);
    }
    ref(ref&& other) noexcept : ref(static_cast<const ref&>(other)) {}

    template<class U>
        requires (std::is_same_v<std::remove_const_t<U>, Owner> &&
                  std::is_convertible_v<U*, T*>)
    [[clang::always_inline]] ref(const ref<U>& other) noexcept : member_{} {
        detail::copy_resource_identity(member_, other.get());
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
