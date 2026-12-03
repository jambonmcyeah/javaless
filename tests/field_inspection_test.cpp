#include <javaless/core/detail/field_inspection.hpp>

#include <cstdio>
#include <type_traits>

namespace {

namespace inspection = jl::detail::inspection;

class Scalar {
    int value_ = 7;
};

class Pointer {
    int* value_ = nullptr;
};

class Leaf {
public:
    Leaf() noexcept { ++constructions; }
    Leaf(const Leaf&) noexcept = delete;
    Leaf(Leaf&&) noexcept = delete;
    ~Leaf() noexcept { ++destructors; }

    [[nodiscard]] int* value() const noexcept { return value_; }
    inline static int constructions = 0;
    inline static int destructors = 0;

private:
    int* value_ = nullptr;
};

class Frontend {
public:
    Frontend() noexcept = default;
    [[nodiscard]] int* value() const noexcept { return leaf_.value(); }

private:
    Leaf leaf_;
};

class Two {
    int first_ = 1;
    int second_ = 2;
};
class Bits { unsigned bits_ : 2 = 1; };
class Volatile { volatile int value_ = 1; };
class Constant { const int value_ = 1; };
class Boolean { bool value_ = true; };
class Short { short value_ = 1; };
class Array { int values_[2]{}; };
struct Aggregate { int value = 1; };
class AggregateFrontend { Aggregate value_; };
struct Base { int value = 1; };
class Derived : Base { int other_ = 1; };
class Empty {};
class Incomplete;
union Union { int first; int second; };

class PrivateAddress {
public:
    PrivateAddress() noexcept = default;

private:
    constexpr PrivateAddress* operator&() noexcept { return __builtin_addressof(*this); }
    [[maybe_unused]] int value_ = 1;
};

class DeletedAddress {
public:
    DeletedAddress() noexcept = default;
    DeletedAddress* operator&() noexcept = delete;

private:
    [[maybe_unused]] int value_ = 1;
};

class ObservableAddress {
public:
    ObservableAddress() noexcept = default;
    constexpr ObservableAddress* operator&() noexcept {
        if !consteval { ++calls; }
        return __builtin_addressof(*this);
    }
    inline static int calls = 0;

private:
    [[maybe_unused]] int value_ = 1;
};

template<class Member>
class AddressFrontend { Member value_; };

template<class Expected>
struct Is {
    template<class Actual>
    constexpr bool operator()(std::type_identity<Actual>) const noexcept {
        return std::is_same_v<Expected, Actual>;
    }
};

struct MutableScalar {
    template<class T>
    constexpr bool operator()(std::type_identity<T>) const noexcept {
        return std::is_scalar_v<T> && !std::is_const_v<T> && !std::is_volatile_v<T>;
    }
};

static_assert(inspection::single_field_satisfies<Scalar, Is<int>>());
static_assert(inspection::single_field_satisfies<Pointer, Is<int*>>());
static_assert(inspection::single_field_satisfies<Leaf, Is<int*>>());
static_assert(inspection::single_field_satisfies<Frontend, Is<Leaf>>());
static_assert(inspection::single_field_satisfies<const Frontend, Is<const Leaf>>());
static_assert(inspection::single_field_satisfies<Volatile, Is<volatile int>>());
static_assert(inspection::single_field_satisfies<Constant, Is<const int>>());
static_assert(inspection::single_field_satisfies<Array, Is<int[2]>>());
static_assert(inspection::single_field_satisfies<Boolean, MutableScalar>());
static_assert(inspection::single_field_satisfies<Short, MutableScalar>());
static_assert(!inspection::single_field_satisfies<Two, MutableScalar>());
static_assert(!inspection::single_field_satisfies<Bits, MutableScalar>());
static_assert(!inspection::single_field_satisfies<Volatile, MutableScalar>());
static_assert(!inspection::single_field_satisfies<Constant, MutableScalar>());
static_assert(!inspection::single_field_satisfies<AggregateFrontend, MutableScalar>());
static_assert(!inspection::single_field_satisfies<Derived, MutableScalar>());
static_assert(!inspection::single_field_satisfies<Empty, MutableScalar>());
static_assert(!inspection::single_field_satisfies<int, MutableScalar>());
static_assert(!inspection::single_field_satisfies<Incomplete, MutableScalar>());
static_assert(!inspection::single_field_satisfies<Union, MutableScalar>());
static_assert(!inspection::single_field_satisfies<AddressFrontend<PrivateAddress>, Is<PrivateAddress>>());
static_assert(!inspection::single_field_satisfies<AddressFrontend<DeletedAddress>, Is<DeletedAddress>>());
static_assert(!inspection::single_field_satisfies<AddressFrontend<ObservableAddress>, Is<ObservableAddress>>());

} // namespace

int main() noexcept {
    if (Leaf::constructions != 0 || Leaf::destructors != 0 || ObservableAddress::calls != 0) return 1;
    int native = 42;
    {
        Frontend owner;
        inspection::visit_single_field(owner, [&native](auto& leaf) noexcept {
            static_assert(std::is_same_v<decltype(leaf), Leaf&>);
            inspection::visit_single_field(leaf, [&native](auto& pointer) noexcept { pointer = &native; });
        });
        if (owner.value() != &native || Leaf::constructions != 1 || Leaf::destructors != 0) return 2;
        const Frontend& read_only = owner;
        int* identity = nullptr;
        inspection::visit_single_field(read_only, [&identity](auto& leaf) noexcept {
            static_assert(std::is_same_v<decltype(leaf), const Leaf&>);
            inspection::visit_single_field(leaf, [&identity](auto& pointer) noexcept {
                static_assert(std::is_same_v<decltype(pointer), int* const&>);
                identity = pointer;
            });
        });
        if (identity != &native || Leaf::constructions != 1 || Leaf::destructors != 0) return 3;
    }
    if (Leaf::destructors != 1 || ObservableAddress::calls != 0) return 4;
    std::puts("Field inspection: shape, normalization and type-only lifetime checks passed");
    return 0;
}
