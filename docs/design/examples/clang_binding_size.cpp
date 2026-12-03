#include <tuple>
#include <type_traits>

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
