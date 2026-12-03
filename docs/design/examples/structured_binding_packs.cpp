#include <concepts>
#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

template<class T>
auto field_count_identity(T& object) noexcept {
    auto& [...fields] = object;
    return std::integral_constant<std::size_t, sizeof...(fields)>{};
}

template<class T>
inline constexpr std::size_t field_count =
    decltype(field_count_identity(std::declval<T&>()))::value;

template<class T>
auto single_field_identity(T& object) noexcept {
    auto& [...fields] = object;
    if constexpr (sizeof...(fields) == 1) {
        return std::type_identity<decltype(fields...[0])>{};
    } else {
        static_assert(sizeof...(fields) == 1, "A single decomposed field is required");
        return std::type_identity<void>{};
    }
}

template<class T>
using single_field_t = typename decltype(single_field_identity(std::declval<T&>()))::type;

struct Empty {};
struct OnePointer { int* pointer; };
struct OneArray { int elements[2]; };
struct OneReference { int& reference; };
struct TwoBaseMembers { int first; int second; };
struct OneBase : TwoBaseMembers {};
struct EmptyBase {};
struct OneMemberPlusEmptyBase : EmptyBase { int value; };

struct PublicMoveOnlyOwner {
    explicit PublicMoveOnlyOwner(int* value) noexcept : pointer(value) {}
    PublicMoveOnlyOwner(const PublicMoveOnlyOwner&) noexcept = delete;
    PublicMoveOnlyOwner(PublicMoveOnlyOwner&&) noexcept = default;
    ~PublicMoveOnlyOwner() noexcept = default;
    int* pointer;
};

class PrivateOwner final {
public:
    explicit PrivateOwner(int* pointer) noexcept : pointer_(pointer) {}
    PrivateOwner(const PrivateOwner&) noexcept = delete;
    PrivateOwner(PrivateOwner&& other) noexcept : pointer_(std::exchange(other.pointer_, nullptr)) {}
    ~PrivateOwner() noexcept { delete pointer_; }
private:
    int* pointer_;
};

// An explicit tuple interface changes what structured binding observes.
// Two private physical fields are exposed as one logical element.
class TupleFacade final {
public:
    template<std::size_t I>
        requires (I == 0)
    int& get() & noexcept { return first_; }
    [[nodiscard]] int second() const noexcept { return second_; }
private:
    int first_ = 1;
    int second_ = 2;
};

namespace std {
template<>
struct tuple_size<TupleFacade> : integral_constant<size_t, 1> {};
template<>
struct tuple_element<0, TupleFacade> { using type = int; };
}

static_assert(__cpp_structured_bindings >= 202411L);
static_assert(__cpp_pack_indexing >= 202311L);
static_assert(field_count<Empty> == 0);
static_assert(field_count<OnePointer> == 1);
static_assert(std::same_as<single_field_t<OnePointer>, int*>);
static_assert(field_count<OneArray> == 1);
static_assert(std::same_as<single_field_t<OneArray>, int[2]>);
static_assert(field_count<OneReference> == 1);
static_assert(std::same_as<single_field_t<OneReference>, int&>);
static_assert(field_count<OneBase> == 2);
static_assert(field_count<OneMemberPlusEmptyBase> == 1);
static_assert(std::same_as<single_field_t<OneMemberPlusEmptyBase>, int>);
static_assert(!std::is_aggregate_v<PublicMoveOnlyOwner>);
static_assert(field_count<PublicMoveOnlyOwner> == 1);
static_assert(std::same_as<single_field_t<PublicMoveOnlyOwner>, int*>);
static_assert(field_count<std::tuple<int, int*>> == 2);
static_assert(field_count<TupleFacade> == 1);
static_assert(std::same_as<single_field_t<TupleFacade>, int>);

template<class T>
concept SingleDecomposedField = std::is_class_v<T> && requires(T& object) {
    requires decltype(field_count_identity(object))::value == 1;
};

static_assert(SingleDecomposedField<OneArray>);
static_assert(SingleDecomposedField<PublicMoveOnlyOwner>);
static_assert(!SingleDecomposedField<OneBase>);

// Clang's builtin makes this guard safely false for inaccessible/invalid
// bindings. Exclude tuple protocols before treating a binding as a data field:
// the builtin trusts tuple_size without validating tuple_element or get.
template<class T>
concept OneDirectField = std::is_class_v<T> &&
    (!requires { sizeof(std::tuple_size<std::remove_cv_t<T>>); }) &&
    requires { requires __builtin_structured_binding_size(T) == 1; };

template<OneDirectField T>
using direct_single_field_t = single_field_t<T>;

template<class T>
concept HasDirectFieldType = requires { typename direct_single_field_t<T>; };

static_assert(HasDirectFieldType<OneArray>);
static_assert(HasDirectFieldType<PublicMoveOnlyOwner>);
static_assert(!HasDirectFieldType<PrivateOwner>);
static_assert(!HasDirectFieldType<OneBase>);
static_assert(!HasDirectFieldType<TupleFacade>);

#if defined(PROBE_PRIVATE_ACCESS)
static_assert(field_count<PrivateOwner> == 1);
#endif

#if defined(PROBE_PRIVATE_SFINAE)
static_assert(!SingleDecomposedField<PrivateOwner>);
#endif

#if defined(PROBE_WRONG_ARITY)
using WrongArity = single_field_t<OneBase>;
#endif

// Friendship remains an explicit access customization, but it can be granted
// once to a helper rather than exposing the private field publicly.
class FriendlyPrivateOwner final {
    template<class T>
    friend auto field_count_identity(T& object) noexcept;
    template<class T>
    friend auto single_field_identity(T& object) noexcept;

public:
    explicit FriendlyPrivateOwner(int* pointer) noexcept : pointer_(pointer) {}
    FriendlyPrivateOwner(const FriendlyPrivateOwner&) noexcept = delete;
    FriendlyPrivateOwner(FriendlyPrivateOwner&& other) noexcept
        : pointer_(std::exchange(other.pointer_, nullptr)) {}
    ~FriendlyPrivateOwner() noexcept { delete pointer_; }

private:
    int* pointer_;
};

static_assert(field_count<FriendlyPrivateOwner> == 1);
static_assert(std::same_as<single_field_t<FriendlyPrivateOwner>, int*>);
