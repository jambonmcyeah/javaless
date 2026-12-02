#pragma once

#include <memory>
#include <new>
#include <type_traits>

namespace javaless {

namespace detail {
struct BorrowedReferenceTag {};
} // namespace detail

// A borrowed value for resource wrappers that explicitly opt in. T provides a
// private noexcept constructor (BorrowedReferenceTag, const T&) and befriends
// ref. That constructor copies the native resource identity without retaining
// it. The resource must remain alive for every use of this value.
//
// The active union member has T's ordinary API and representation, but its
// destructor is deliberately not invoked. Access is const so a borrow cannot
// move out, release, or replace the owning facade. Const resource operations
// may still modify the native object, following T's own contract.
template <class T>
class ref {
    static_assert(std::is_class_v<T> && !std::is_const_v<T> && !std::is_volatile_v<T>);

public:
    explicit ref(const T& owner) noexcept : member_(detail::BorrowedReferenceTag{}, owner) {
        static_assert(noexcept(T(detail::BorrowedReferenceTag{}, owner)));
    }
    ref(T&&) = delete;
    ref(const T&&) = delete;

    ref(const ref& other) noexcept : ref(other.member_) {}
    ref(ref&& other) noexcept : ref(other.member_) {}

    ref& operator=(const ref& other) noexcept {
        if (this != &other) {
            // Replacing a borrowed facade must not release the old resource.
            ::new (static_cast<void*>(std::addressof(member_)))
                T(detail::BorrowedReferenceTag{}, other.member_);
        }
        return *this;
    }
    ref& operator=(ref&& other) noexcept {
        return *this = static_cast<const ref&>(other);
    }

    ~ref() noexcept {}

    [[nodiscard]] const T& get() const noexcept { return member_; }
    [[nodiscard]] const T& operator*() const noexcept { return member_; }
    [[nodiscard]] const T* operator->() const noexcept { return std::addressof(member_); }

private:
    union {
        T member_;
    };
};

template <class T>
ref(const T&) -> ref<T>;

} // namespace javaless
