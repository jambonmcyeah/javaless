#include <tuple>
#include <type_traits>
#include <utility>

template<class T>
concept OneBinding = requires { requires __builtin_structured_binding_size(T) == 1; };

struct Incomplete;
struct One { int value; };
struct Two { int first; int second; };
union AUnion { int value; };
class Private {
    [[maybe_unused]] int value;
    friend constexpr bool friend_sees_one() noexcept;
};
constexpr bool friend_sees_one() noexcept { return __builtin_structured_binding_size(Private) == 1; }
struct TuplePretender { int first; int second; };
namespace std {
template<> struct tuple_size<TuplePretender> : integral_constant<size_t, 1> {};
}
static_assert(OneBinding<One>);
static_assert(!OneBinding<Two>);
static_assert(!OneBinding<int>);
static_assert(!OneBinding<AUnion>);
static_assert(!OneBinding<Incomplete>);
static_assert(!OneBinding<Private>);
static_assert(friend_sees_one());
static_assert(std::is_aggregate_v<TuplePretender>);
static_assert(OneBinding<TuplePretender>);
// No tuple_element or get exists: this count does not prove extraction works.

// For exactly one direct field, this Clang extension also makes extraction
// reliable in C++23: neither structured-binding packs nor pack indexing is
// necessary after the arity guard has succeeded.
template<class T>
concept OneDirectField = std::is_class_v<T> &&
    (!requires { sizeof(std::tuple_size<std::remove_cv_t<T>>); }) && OneBinding<T>;

template<OneDirectField T>
auto single_field_identity(T& object) noexcept {
    auto& [field] = object;
    return std::type_identity<decltype(field)>{};
}

template<OneDirectField T>
using single_field_t = typename decltype(single_field_identity(std::declval<T&>()))::type;

template<class T>
concept HasSingleFieldType = requires { typename single_field_t<T>; };

struct ArrayMember { int elements[2]; };
struct PublicNonAggregate {
    explicit PublicNonAggregate(int initial) noexcept : value(initial) {}
    PublicNonAggregate(const PublicNonAggregate&) noexcept = delete;
    PublicNonAggregate(PublicNonAggregate&&) noexcept = default;
    int value;
};

static_assert(std::is_same_v<single_field_t<One>, int>);
static_assert(std::is_same_v<single_field_t<ArrayMember>, int[2]>);
static_assert(!std::is_aggregate_v<PublicNonAggregate>);
static_assert(std::is_same_v<single_field_t<PublicNonAggregate>, int>);
static_assert(!HasSingleFieldType<Private>);
static_assert(!HasSingleFieldType<Two>);
static_assert(!HasSingleFieldType<TuplePretender>);
