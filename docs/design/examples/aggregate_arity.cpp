#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

namespace detail {
struct any {
    template<class T>
    operator T() const noexcept;
};
}

template<typename T>
concept SingleField = std::is_class_v<T> && std::is_aggregate_v<T> &&
    requires { T{detail::any{}}; } &&
    (!requires { T{detail::any{}, detail::any{}}; });

template<SingleField T>
auto single_field_identity(T& obj) noexcept {
    auto& [field] = obj;
    return std::type_identity<decltype(field)>{};
}

template<SingleField T>
using single_field_t = typename decltype(single_field_identity(std::declval<T&>()))::type;

struct OnePointer { int* pointer; };
struct OneArray { int elements[2]; };
struct OneReference { int& reference; };
struct TwoBaseMembers { int first; int second; };
struct OneBase : TwoBaseMembers {};
struct EmptyBase {};
struct OneMemberPlusEmptyBase : EmptyBase { int value; };
struct OneUniquePointer { std::unique_ptr<int> pointer; };

class PrivateOwner final {
public:
    explicit PrivateOwner(int* pointer) noexcept : pointer_(pointer) {}
    PrivateOwner(const PrivateOwner&) noexcept = delete;
    PrivateOwner(PrivateOwner&& other) noexcept : pointer_(std::exchange(other.pointer_, nullptr)) {}
    ~PrivateOwner() noexcept { delete pointer_; }
private:
    int* pointer_;
};

struct PublicMoveOnlyOwner {
    PublicMoveOnlyOwner(const PublicMoveOnlyOwner&) noexcept = delete;
    PublicMoveOnlyOwner(PublicMoveOnlyOwner&&) noexcept = default;
    ~PublicMoveOnlyOwner() noexcept = default;
    int* pointer;
};

static_assert(SingleField<OnePointer>);
static_assert(std::same_as<single_field_t<OnePointer>, int*>);
static_assert(!SingleField<OneArray>);
static_assert(!SingleField<OneReference>);
static_assert(SingleField<OneBase>);
static_assert(!SingleField<OneMemberPlusEmptyBase>);
static_assert(SingleField<OneUniquePointer>);
static_assert(!SingleField<PrivateOwner>);
static_assert(!SingleField<PublicMoveOnlyOwner>);

// Define PROBE_BASE_BINDING to demonstrate that the concept's accepted OneBase
// cannot be decomposed using its advertised single_field_t alias.
#if defined(PROBE_BASE_BINDING)
using Misclassified = single_field_t<OneBase>;
#endif

// The non-aggregate public owner can be decomposed despite failing SingleField.
auto public_owner_member_type(PublicMoveOnlyOwner& owner) noexcept {
    auto& [field] = owner;
    return std::type_identity<decltype(field)>{};
}

// Private state remains inaccessible to an external structured binding.
#if defined(PROBE_PRIVATE_BINDING)
auto private_owner_member_type(PrivateOwner& owner) noexcept {
    auto& [field] = owner;
    return std::type_identity<decltype(field)>{};
}
#endif
