#include <javaless/core/ref.hpp>

#include <array>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace reference_test {

class NativeFrontend;

class [[clang::trivial_abi]] NativeOwner final {
public:
    explicit NativeOwner(int* native) noexcept : native_(native) {}
    NativeOwner(const NativeOwner&) = delete;
    NativeOwner& operator=(const NativeOwner&) = delete;
    NativeOwner(NativeOwner&& other) noexcept : native_(other.release()) { ++moves; }
    NativeOwner& operator=(NativeOwner&& other) noexcept {
        if (this != &other) {
            if (native_) ++releases;
            native_ = other.release();
            ++moves;
        }
        return *this;
    }
    ~NativeOwner() noexcept { if (native_) ++releases; }

    [[nodiscard]] int* native_handle() const noexcept { return native_; }
    [[nodiscard]] int* release() noexcept { return std::exchange(native_, nullptr); }
    [[nodiscard]] int value() const noexcept { return *native_; }
    void set_value(int value) const noexcept { *native_ = value; }

    inline static int releases = 0;
    inline static int moves = 0;

private:
    template<class> friend class jl::ref;
    friend class NativeFrontend;
    NativeOwner(jl::detail::BorrowedReferenceTag, const NativeOwner& owner) noexcept
        : native_(owner.native_) {}
    int* native_;
};

// The frontend owns its selected backend by value. Both are real objects, and
// borrowing constructs both layers through narrowly permitted constructors.
class [[clang::trivial_abi]] NativeFrontend final {
public:
    explicit NativeFrontend(int* native) noexcept : backend_(native) {}
    NativeFrontend(const NativeFrontend&) = delete;
    NativeFrontend& operator=(const NativeFrontend&) = delete;
    NativeFrontend(NativeFrontend&&) noexcept = default;
    NativeFrontend& operator=(NativeFrontend&&) noexcept = default;
    ~NativeFrontend() noexcept = default;

    [[nodiscard]] int* native_handle() const noexcept { return backend_.native_handle(); }
    [[nodiscard]] int* release() noexcept { return backend_.release(); }
    [[nodiscard]] int value() const noexcept { return backend_.value(); }
    void set_value(int value) const noexcept { backend_.set_value(value); }

private:
    template<class> friend class jl::ref;
    NativeFrontend(jl::detail::BorrowedReferenceTag tag,
                   const NativeFrontend& owner) noexcept : backend_(tag, owner.backend_) {}
    NativeOwner backend_;
};

struct Base {
    int value;
};
struct Derived : Base {};

struct Grid {
    std::array<int, 4> values;
    [[nodiscard]] int& operator[](int row, int column) noexcept { return values[row * 2 + column]; }
    [[nodiscard]] const int& operator[](int row, int column) const noexcept { return values[row * 2 + column]; }
};

struct Callback {
    int total = 0;
    int operator()(int value) noexcept { total += value; return total; }
};

// Preferred opt-in: no friendship with ref or any frontend, and no trait
// specialization outside the owner's own declaration.
class [[clang::trivial_abi]] TokenOwner final {
public:
    static constexpr bool enable_resource_ref = true;

    explicit TokenOwner(int* native) noexcept : native_(native) {}
    explicit TokenOwner(jl::borrowed<TokenOwner> source) noexcept
        : native_(source(&TokenOwner::native_)) {}
    TokenOwner(const TokenOwner&) noexcept = delete;
    TokenOwner& operator=(const TokenOwner&) noexcept = delete;
    TokenOwner(TokenOwner&& other) noexcept : native_(other.release()) { ++moves; }
    TokenOwner& operator=(TokenOwner&& other) noexcept {
        if (this != &other) {
            if (native_) ++releases;
            native_ = other.release();
            ++moves;
        }
        return *this;
    }
    ~TokenOwner() noexcept { if (native_) ++releases; }

    [[nodiscard]] int* native_handle() const noexcept { return native_; }
    [[nodiscard]] int* release() noexcept { return std::exchange(native_, nullptr); }
    [[nodiscard]] int value() const noexcept { return *native_; }
    void set_value(int value) const noexcept { *native_ = value; }

    inline static int moves = 0;
    inline static int releases = 0;

private:
    int* native_;
};

class [[clang::trivial_abi]] IntegerOwner final {
public:
    static constexpr bool enable_resource_ref = true;

    explicit IntegerOwner(int native) noexcept : native_(native) {}
    explicit IntegerOwner(jl::borrowed<IntegerOwner> source) noexcept
        : native_(source(&IntegerOwner::native_)) {}
    IntegerOwner(const IntegerOwner&) noexcept = delete;
    IntegerOwner& operator=(const IntegerOwner&) noexcept = delete;
    IntegerOwner(IntegerOwner&& other) noexcept : native_(std::exchange(other.native_, -1)) { ++moves; }
    IntegerOwner& operator=(IntegerOwner&&) noexcept = delete;
    ~IntegerOwner() noexcept { if (native_ >= 0) ++releases; }

    [[nodiscard]] int value() const noexcept { return native_; }

    inline static int moves = 0;
    inline static int releases = 0;

private:
    int native_;
};

// Same size/ABI eligibility as a scalar native owner, but no semantic opt-in.
class [[clang::trivial_abi]] SmallData final {
public:
    explicit SmallData(int value) noexcept : value_(value) {}
    SmallData(const SmallData&) noexcept = delete;
    SmallData& operator=(const SmallData&) noexcept = delete;
    SmallData(SmallData&& other) noexcept : value_(std::exchange(other.value_, 0)) { ++moves; }
    SmallData& operator=(SmallData&&) noexcept = delete;
    ~SmallData() noexcept { ++destructions; }

    [[nodiscard]] int value() const noexcept { return value_; }
    void set_value(int value) const noexcept { value_ = value; }

    inline static int moves = 0;
    inline static int destructions = 0;

private:
    mutable int value_;
};

class CompositeData final {
public:
    static constexpr bool enable_resource_ref = false;

    explicit CompositeData(int value) noexcept : value_(std::make_unique<int>(value)) {}
    CompositeData(const CompositeData&) noexcept = delete;
    CompositeData& operator=(const CompositeData&) noexcept = delete;
    CompositeData(CompositeData&& other) noexcept
        : value_(std::move(other.value_)), extra_(other.extra_) { ++moves; }
    CompositeData& operator=(CompositeData&&) noexcept = delete;
    ~CompositeData() noexcept { ++destructions; }

    [[nodiscard]] int value() const noexcept { return *value_; }
    void set_value(int value) const noexcept { *value_ = value; }

    inline static int moves = 0;
    inline static int destructions = 0;

private:
    std::unique_ptr<int> value_;
    std::array<int, 4> extra_{};
};

// One implementation supports both categories of backend. Ineligible
// backends disable the facade constructor and retain actual reference storage.
template<class Backend>
class [[clang::trivial_abi]] Frontend final {
public:
    static constexpr bool enable_resource_ref = jl::ResourceReferenceOwner<Backend>;

    template<class... Args>
        requires std::constructible_from<Backend, Args...>
    explicit Frontend(std::in_place_t, Args&&... args) noexcept
        : backend_(std::forward<Args>(args)...) {}

    explicit Frontend(jl::borrowed<Frontend> source) noexcept
        requires jl::ResourceReferenceOwner<Backend>
        : backend_(source(&Frontend::backend_)) {}

    Frontend(const Frontend&) noexcept = delete;
    Frontend& operator=(const Frontend&) noexcept = delete;
    Frontend(Frontend&&) noexcept = default;
    Frontend& operator=(Frontend&&) noexcept = default;
    ~Frontend() noexcept = default;

    [[nodiscard]] int value() const noexcept { return backend_.value(); }
    void set_value(int value) const noexcept { backend_.set_value(value); }

    [[nodiscard]] auto release() noexcept
        requires requires(Backend& backend) { backend.release(); }
    {
        return backend_.release();
    }

private:
    Backend backend_;
};

struct TokenFields {
    int* pointer;
    int identity;
    volatile int volatile_value;
    TokenOwner resource;
    SmallData ordinary;
    std::unique_ptr<int> owning_data;
    int array[2];
};

// Its representation is eligible, but the new opt-in promises a usable token
// constructor as well. The concept must diagnose that missing contract early.
struct [[clang::trivial_abi]] MissingTokenConstructor {
    static constexpr bool enable_resource_ref = true;
    MissingTokenConstructor(const MissingTokenConstructor&) noexcept = delete;
    MissingTokenConstructor(MissingTokenConstructor&&) noexcept = default;
    ~MissingTokenConstructor() noexcept = default;
    int* native;
};

class Incomplete;

} // namespace reference_test

namespace jl {
template<>
inline constexpr bool enable_resource_ref<reference_test::NativeOwner> = true;
template<>
inline constexpr bool enable_resource_ref<reference_test::NativeFrontend> = true;
} // namespace jl

namespace {

using jl::ref;
using reference_test::NativeOwner;
using reference_test::NativeFrontend;
using reference_test::TokenOwner;
using reference_test::IntegerOwner;
using reference_test::SmallData;
using reference_test::CompositeData;
using reference_test::Frontend;
using reference_test::TokenFields;

template<class T>
concept ReleasesThroughBorrow = requires(T& value) { value->release(); };

template<class T>
concept CanAssignInteger = requires(T& value) { value = 1; };

template<class Owner, class Member>
concept TokenCanSelect = requires(jl::borrowed<Owner> token, Member Owner::* member) {
    token(member);
};

static_assert(jl::enable_resource_ref<TokenOwner>);
static_assert(jl::enable_resource_ref<reference_test::MissingTokenConstructor>);
static_assert(!jl::ResourceReferenceOwner<reference_test::MissingTokenConstructor>);
static_assert(sizeof(ref<reference_test::Incomplete>) == sizeof(void*));
static_assert(jl::ResourceReferenceOwner<TokenOwner>);
static_assert(jl::ResourceReferenceOwner<Frontend<TokenOwner>>);
static_assert(jl::ResourceReferenceOwner<Frontend<Frontend<TokenOwner>>>);
static_assert(jl::ResourceReferenceOwner<Frontend<IntegerOwner>>);
static_assert(sizeof(ref<Frontend<IntegerOwner>>) == sizeof(int));
static_assert(!jl::enable_resource_ref<SmallData>);
static_assert(!jl::ResourceReferenceOwner<SmallData>);
static_assert(!jl::enable_resource_ref<Frontend<SmallData>>);
static_assert(!jl::ResourceReferenceOwner<Frontend<SmallData>>);
static_assert(!jl::enable_resource_ref<CompositeData>);
static_assert(!jl::enable_resource_ref<Frontend<CompositeData>>);
static_assert(!jl::ResourceReferenceOwner<Frontend<CompositeData>>);
static_assert(__is_trivially_relocatable(Frontend<TokenOwner>));
static_assert(__is_trivially_relocatable(Frontend<SmallData>));
static_assert(!__is_trivially_relocatable(Frontend<CompositeData>));
static_assert(sizeof(SmallData) <= sizeof(void*));
static_assert(sizeof(ref<Frontend<TokenOwner>>) == sizeof(int*));
static_assert(sizeof(ref<Frontend<SmallData>>) == sizeof(void*));
static_assert(sizeof(ref<Frontend<CompositeData>>) == sizeof(void*));
static_assert(std::is_same_v<decltype(std::declval<ref<Frontend<TokenOwner>>>().get()),
                             const Frontend<TokenOwner>&>);
static_assert(std::is_same_v<decltype(std::declval<ref<Frontend<SmallData>>>().get()),
                             Frontend<SmallData>&>);
static_assert(std::is_same_v<decltype(std::declval<ref<const Frontend<CompositeData>>>().get()),
                             const Frontend<CompositeData>&>);
static_assert(!std::is_constructible_v<ref<Frontend<SmallData>>, Frontend<SmallData>&&>);
static_assert(!std::is_constructible_v<ref<Frontend<CompositeData>>, Frontend<CompositeData>&&>);
static_assert(!std::is_constructible_v<ref<const Frontend<CompositeData>>, Frontend<CompositeData>&&>);
static_assert(std::is_convertible_v<ref<Frontend<CompositeData>>, ref<const Frontend<CompositeData>>>);
static_assert(!std::is_convertible_v<ref<const Frontend<CompositeData>>, ref<Frontend<CompositeData>>>);
static_assert(!std::is_constructible_v<Frontend<SmallData>, jl::borrowed<Frontend<SmallData>>>);
static_assert(!std::is_constructible_v<Frontend<CompositeData>, jl::borrowed<Frontend<CompositeData>>>);
static_assert(std::is_nothrow_constructible_v<Frontend<TokenOwner>, jl::borrowed<Frontend<TokenOwner>>>);
static_assert(!std::is_default_constructible_v<jl::borrowed<TokenOwner>>);
static_assert(!std::is_aggregate_v<jl::borrowed<TokenOwner>>);
static_assert(!std::is_trivially_copyable_v<jl::borrowed<TokenOwner>>);
static_assert(!std::is_constructible_v<jl::borrowed<TokenOwner>, TokenOwner&>);
static_assert(!std::is_constructible_v<jl::borrowed<TokenOwner>, const TokenOwner&>);
static_assert(!std::is_constructible_v<jl::borrowed<TokenOwner>, TokenOwner*>);
static_assert(!std::is_constructible_v<TokenOwner, decltype(std::move(*std::declval<ref<TokenOwner>>()))>);
static_assert(!std::is_constructible_v<Frontend<TokenOwner>,
                                     decltype(std::move(*std::declval<ref<Frontend<TokenOwner>>>()))>);
static_assert(!std::is_convertible_v<ref<Frontend<TokenOwner>>, const Frontend<TokenOwner>&>);
static_assert(!ReleasesThroughBorrow<ref<TokenOwner>>);
static_assert(!ReleasesThroughBorrow<ref<Frontend<TokenOwner>>>);
static_assert(!std::is_copy_assignable_v<ref<Frontend<TokenOwner>>>);
static_assert(!std::is_move_assignable_v<ref<Frontend<TokenOwner>>>);
static_assert(std::is_nothrow_copy_constructible_v<ref<Frontend<TokenOwner>>>);
static_assert(std::is_nothrow_move_constructible_v<ref<Frontend<TokenOwner>>>);
static_assert(std::is_nothrow_destructible_v<ref<Frontend<TokenOwner>>>);
static_assert(TokenCanSelect<TokenFields, int*>);
static_assert(TokenCanSelect<TokenFields, int>);
static_assert(TokenCanSelect<TokenFields, TokenOwner>);
static_assert(!TokenCanSelect<TokenFields, volatile int>);
static_assert(!TokenCanSelect<TokenFields, SmallData>);
static_assert(!TokenCanSelect<TokenFields, std::unique_ptr<int>>);
static_assert(!TokenCanSelect<TokenFields, int[2]>);
static_assert(std::is_same_v<decltype(std::declval<jl::borrowed<TokenFields>>()(&TokenFields::pointer)), int*>);
static_assert(std::is_same_v<decltype(std::declval<jl::borrowed<TokenFields>>()(&TokenFields::identity)), int>);
static_assert(std::is_same_v<decltype(std::declval<jl::borrowed<TokenFields>>()(&TokenFields::resource)),
                             jl::borrowed<TokenOwner>>);

static_assert(sizeof(ref<int>) == sizeof(int*));
static_assert(sizeof(ref<std::string>) == sizeof(std::string*));
static_assert(sizeof(ref<NativeOwner>) == sizeof(int*));
static_assert(sizeof(ref<const NativeOwner>) == sizeof(int*));
static_assert(jl::ResourceReferenceOwner<NativeOwner>);
static_assert(jl::ResourceReferenceOwner<const NativeOwner>);
static_assert(jl::ResourceReferenceOwner<NativeFrontend>);
static_assert(!jl::ResourceReferenceOwner<std::string>);
static_assert(sizeof(NativeFrontend) == sizeof(NativeOwner));
static_assert(sizeof(ref<NativeFrontend>) == sizeof(int*));
static_assert(!std::is_convertible_v<ref<NativeFrontend>, NativeFrontend>);
static_assert(!std::is_copy_assignable_v<ref<NativeFrontend>>);
static_assert(!std::is_move_assignable_v<ref<NativeFrontend>>);
static_assert(!std::is_constructible_v<ref<const NativeFrontend>, NativeFrontend&&>);
static_assert(!ReleasesThroughBorrow<ref<NativeFrontend>>);
static_assert(!std::is_default_constructible_v<ref<int>>);
static_assert(!std::is_default_constructible_v<ref<NativeOwner>>);
static_assert(std::is_convertible_v<int&, ref<int>>);
static_assert(std::is_convertible_v<int&, ref<const int>>);
static_assert(std::is_convertible_v<const int&, ref<const int>>);
static_assert(!std::is_constructible_v<ref<int>, const int&>);
static_assert(!std::is_constructible_v<ref<int>, int&&>);
static_assert(!std::is_constructible_v<ref<const int>, int&&>);
static_assert(!std::is_constructible_v<ref<const int>, const int&&>);
static_assert(!std::is_constructible_v<ref<const std::string>, const char*>);
static_assert(std::is_convertible_v<ref<int>, int&>);
static_assert(std::is_convertible_v<ref<int>, ref<const int>>);
static_assert(!std::is_convertible_v<ref<const int>, ref<int>>);
static_assert(!std::is_assignable_v<ref<const int>&, ref<const int>>);
static_assert(!CanAssignInteger<ref<const int>>);
static_assert(std::is_convertible_v<reference_test::Derived&, ref<reference_test::Base>>);
static_assert(std::is_convertible_v<ref<reference_test::Derived>, ref<const reference_test::Base>>);
static_assert(!std::is_constructible_v<ref<const reference_test::Base>, reference_test::Derived&&>);
static_assert(std::is_nothrow_copy_constructible_v<ref<int>>);
static_assert(std::is_nothrow_move_constructible_v<ref<int>>);
static_assert(std::is_nothrow_copy_assignable_v<ref<int>>);
static_assert(std::is_nothrow_destructible_v<ref<int>>);
static_assert(noexcept(std::declval<ref<std::string>&>() = std::declval<std::string>()));
static_assert(noexcept(std::declval<ref<std::string>>() == std::declval<ref<std::string>>()));
static_assert(noexcept(std::declval<ref<std::string>>() <=> std::declval<std::string>()));
static_assert(noexcept(std::declval<ref<reference_test::Callback>>()(1)));
static_assert(noexcept(std::declval<ref<reference_test::Grid>>()[0, 0]));

static_assert(std::is_convertible_v<NativeOwner&, ref<NativeOwner>>);
static_assert(std::is_convertible_v<NativeOwner&, ref<const NativeOwner>>);
static_assert(std::is_convertible_v<const NativeOwner&, ref<const NativeOwner>>);
static_assert(!std::is_convertible_v<const NativeOwner&, ref<NativeOwner>>);
static_assert(!std::is_constructible_v<ref<NativeOwner>, NativeOwner&&>);
static_assert(!std::is_constructible_v<ref<const NativeOwner>, NativeOwner&&>);
static_assert(!std::is_constructible_v<ref<const NativeOwner>, const NativeOwner&&>);
static_assert(std::is_convertible_v<ref<NativeOwner>, ref<const NativeOwner>>);
static_assert(!std::is_convertible_v<ref<const NativeOwner>, ref<NativeOwner>>);
static_assert(std::is_same_v<decltype(std::declval<ref<NativeOwner>>().get()), const NativeOwner&>);
static_assert(std::is_convertible_v<ref<NativeOwner>&, const NativeOwner&>);
static_assert(!std::is_convertible_v<ref<NativeOwner>, const NativeOwner&>);
static_assert(!std::is_convertible_v<ref<NativeOwner>, NativeOwner&>);
static_assert(!std::is_convertible_v<ref<NativeOwner>, NativeOwner>);
static_assert(!std::is_constructible_v<NativeOwner, decltype(std::move(*std::declval<ref<NativeOwner>>()))>);
static_assert(!ReleasesThroughBorrow<ref<NativeOwner>>);
static_assert(!std::is_copy_assignable_v<ref<NativeOwner>>);
static_assert(!std::is_move_assignable_v<ref<NativeOwner>>);
static_assert(!std::is_assignable_v<ref<NativeOwner>&, NativeOwner&>);
static_assert(std::is_nothrow_copy_constructible_v<ref<NativeOwner>>);
static_assert(std::is_nothrow_move_constructible_v<ref<NativeOwner>>);
static_assert(std::is_nothrow_destructible_v<ref<NativeOwner>>);

int checks = 0;
int failures = 0;

void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", description);
    }
}

void increment(int& value) noexcept { ++value; }

int read_native(ref<const NativeOwner> value) noexcept { return value->value(); }

void test_ordinary_aliases() noexcept {
    int left = 7;
    int right = 23;
    ref first = left;
    ref second = right;
    ref copied = first;
    static_assert(std::is_same_v<decltype(copied), ref<int>>);
    check(std::addressof(first.get()) == &left && std::addressof(copied.get()) == &left,
          "construction and CTAD copying preserve the original reference");
    first = second;
    check(left == 23 && right == 23 && std::addressof(first.get()) == &left,
          "ref assignment copies the value without rebinding");
    first = 41;
    check(left == 41 && right == 23 && copied == 41,
          "value assignment and existing aliases still target the original object");
    first = std::move(second);
    check(left == 23 && std::addressof(first.get()) == &left && std::addressof(second.get()) == &right,
          "assignment from a moved ref does not move either reference binding");
    ref moved = std::move(copied);
    check(std::addressof(moved.get()) == &left && std::addressof(copied.get()) == &left,
          "moving a borrow leaves both values aliasing the same live object");
    increment(first);
    ++first;
    first += 3;
    check(left == 28 && first + 2 == 30, "implicit T& supports mutation and built-in arithmetic");
    const ref<int> const_wrapper = first;
    *const_wrapper = 35;
    check(left == 35, "constness of the wrapper does not add const to its referent");
    ref<const int> immutable = first;
    check(std::addressof(immutable.get()) == &left && immutable == 35,
          "adding referent const preserves identity");
    std::optional<ref<int>> optional = first;
    optional.emplace(right);
    *optional = 66;
    check(right == 66 && left == 35, "explicit optional emplacement can replace a borrow");

    reference_test::Derived derived{{9}};
    ref<reference_test::Base> base = derived;
    base->value = 12;
    ref<const reference_test::Base> read_only = ref{derived};
    check(derived.value == 12 && read_only->value == 12,
          "compatible base and const references bind to the actual object");
}

void test_owned_data_and_forwarded_operations() noexcept {
    std::string text(128, 'a');
    const auto* original_storage = text.data();
    ref text_ref = text;
    ref copied = text_ref;
    check(text.data() == original_storage && copied->data() == original_storage,
          "borrowing and copying a data-owning object do not copy its storage");
    text_ref[3] = 'z';
    check(text[3] == 'z' && &text_ref[3] == &text[3], "index forwarding returns the genuine element reference");
    text_ref = std::string{"hello"};
    check(text == "hello" && std::addressof(text_ref.get()) == &text,
          "assignment to an owning ordinary type mutates the original owner");
    std::string other = "world";
    ref other_ref = other;
    check(text_ref == text && text == text_ref && text_ref != other_ref,
          "equality works for refs, underlying values, and reversed operands");
    check(text_ref < other_ref && text_ref < other && other > text_ref,
          "three-way comparison forwards heterogeneous and reversed operands");

    std::vector<int> values{1, 2, 3};
    ref values_ref = values;
    values_ref[1] = 17;
    check(values[1] == 17 && values_ref->data() == values.data(),
          "containers retain their allocation and mutable element aliases");
    reference_test::Grid grid{{1, 2, 3, 4}};
    ref grid_ref = grid;
    grid_ref[1, 0] = 29;
    ref<const reference_test::Grid> const_grid = grid_ref;
    check(grid.values[2] == 29 && const_grid[1, 0] == 29,
          "C++23 multidimensional indexing preserves const and mutable references");
    reference_test::Callback callback;
    ref callback_ref = callback;
    check(callback_ref(3) == 3 && callback_ref(4) == 7 && callback.total == 7,
          "call forwarding operates on the existing callable instance");
    int array[] = {2, 4};
    ref array_ref = array;
    array_ref[0] = 8;
    check(array[0] == 8, "ordinary array references remain usable without decay");
}

void test_resource_facades() noexcept {
    NativeOwner::moves = 0;
    NativeOwner::releases = 0;
    int value = 7;
    {
        NativeOwner owner(&value);
        {
            ref borrowed = owner;
            ref copied = borrowed;
            ref moved = std::move(copied);
            ref<const NativeOwner> immutable = borrowed;
            const NativeOwner& owner_view = owner;
            ref from_const = owner_view;
            static_assert(std::is_same_v<decltype(from_const), ref<const NativeOwner>>);
            check(borrowed->native_handle() == &value && moved->native_handle() == &value &&
                      copied->native_handle() == &value && immutable->native_handle() == &value,
                  "resource copies and moves preserve the same borrowed native identity");
            check(std::addressof(borrowed.get()) != &owner,
                  "resource ref contains a real facade rather than a pointer to the owning wrapper");
            check(NativeOwner::moves == 0 && NativeOwner::releases == 0 && owner.native_handle() == &value,
                  "creating borrowed facades never moves or releases native ownership");
            borrowed->set_value(42);
            check(value == 42 && read_native(owner) == 42 && read_native(borrowed) == 42 &&
                      read_native(from_const) == 42,
                  "const facade operations and implicit compatible ref conversion access the live resource");
        }
        check(NativeOwner::releases == 0 && owner.native_handle() == &value,
              "destroying every borrowed facade leaves the sole owner intact");
    }
    check(NativeOwner::releases == 1, "only destruction of the actual owner releases the resource");
}

void test_nested_frontend_backend_facade() noexcept {
    NativeOwner::moves = 0;
    NativeOwner::releases = 0;
    int native = 13;
    {
        NativeFrontend owner(&native);
        {
            ref borrowed = owner;
            ref copied = borrowed;
            ref moved = std::move(copied);
            ref<const NativeFrontend> immutable = borrowed;
            check(borrowed->native_handle() == &native && moved->native_handle() == &native &&
                      copied->native_handle() == &native && immutable->native_handle() == &native,
                  "nested frontend/backend facades retain the direct native identity");
            check(std::addressof(borrowed.get()) != &owner && NativeOwner::moves == 0,
                  "nested borrowing constructs real facade objects without stealing the backend");
            moved->set_value(51);
            check(owner.value() == 51 && immutable->value() == 51,
                  "nested const facade operations reach the same live native resource");
        }
        check(NativeOwner::releases == 0 && owner.native_handle() == &native,
              "destroying frontend borrows suppresses nested backend cleanup");
    }
    check(NativeOwner::releases == 1 && NativeOwner::moves == 0,
          "only the real frontend owner destroys its actual backend resource");
}

void test_token_frontend_backend_facades() noexcept {
    TokenOwner::moves = 0;
    TokenOwner::releases = 0;
    int native = 17;
    {
        Frontend<TokenOwner> owner(std::in_place, &native);
        {
            ref borrowed = owner;
            ref copied = borrowed;
            ref moved = std::move(copied);
            ref<const Frontend<TokenOwner>> immutable = borrowed;
            const auto& const_owner = owner;
            ref from_const = const_owner;
            check(std::addressof(borrowed.get()) != &owner &&
                      std::addressof(copied.get()) != std::addressof(borrowed.get()),
                  "tokens construct distinct genuine frontend/backend facades");
            moved->set_value(53);
            check(owner.value() == 53 && copied->value() == 53 &&
                      immutable->value() == 53 && from_const->value() == 53,
                  "generic resource frontend copies, moves and const views share the live identity");
            check(TokenOwner::moves == 0 && TokenOwner::releases == 0,
                  "nested tokens never move, retain or release the owner's resource");
        }
        check(TokenOwner::releases == 0 && owner.value() == 53,
              "destroying token-built frontend references suppresses nested cleanup");
    }
    check(TokenOwner::releases == 1 && TokenOwner::moves == 0,
          "only the actual token-enabled frontend destroys its owning backend");

    TokenOwner::releases = 0;
    {
        Frontend<Frontend<TokenOwner>> owner(std::in_place, std::in_place, &native);
        {
            ref borrowed = owner;
            borrowed->set_value(67);
            check(owner.value() == 67 && TokenOwner::moves == 0 && TokenOwner::releases == 0,
                  "construction tokens compose through multiple owning wrapper layers");
        }
        check(TokenOwner::releases == 0, "recursive facades suppress every nested destructor");
    }
    check(TokenOwner::releases == 1, "recursive wrappers still have exactly one real resource owner");
}

void test_integer_identity_frontend() noexcept {
    IntegerOwner::moves = 0;
    IntegerOwner::releases = 0;
    {
        Frontend<IntegerOwner> owner(std::in_place, 37);
        {
            ref borrowed = owner;
            ref copied = borrowed;
            ref moved = std::move(copied);
            ref<const Frontend<IntegerOwner>> immutable = borrowed;
            check(borrowed->value() == 37 && copied->value() == 37 &&
                      moved->value() == 37 && immutable->value() == 37,
                  "integer native identities compose through generic frontend tokens");
        }
        check(IntegerOwner::moves == 0 && IntegerOwner::releases == 0 && owner.value() == 37,
              "integer facade construction and destruction leave the real identity intact");
    }
    check(IntegerOwner::moves == 0 && IntegerOwner::releases == 1,
          "only the real integer owner releases its native identity");
}

template<class Backend>
void test_ordinary_frontend_backend() noexcept {
    Backend::moves = 0;
    Backend::destructions = 0;
    {
        Frontend<Backend> owner(std::in_place, 19);
        {
            ref borrowed = owner;
            ref copied = borrowed;
            ref moved = std::move(copied);
            ref<const Frontend<Backend>> immutable = borrowed;
            const auto& const_owner = owner;
            ref from_const = const_owner;
            check(std::addressof(borrowed.get()) == &owner &&
                      std::addressof(copied.get()) == &owner &&
                      std::addressof(moved.get()) == &owner &&
                      std::addressof(immutable.get()) == &owner &&
                      std::addressof(from_const.get()) == &owner,
                  "ordinary backend frontend refs retain the actual owner through copying and const conversion");
            moved->set_value(71);
            check(owner.value() == 71 && copied->value() == 71 && immutable->value() == 71,
                  "ordinary generic frontend references operate on the original backend data");
            check(Backend::moves == 0 && Backend::destructions == 0,
                  "ordinary frontend borrowing never constructs or destroys a backend facade");
        }
        check(Backend::moves == 0 && Backend::destructions == 0 && owner.value() == 71,
              "destroying ordinary frontend references preserves all owning data");
    }
    check(Backend::moves == 0 && Backend::destructions == 1,
          "the actual ordinary frontend executes its backend destructor exactly once");
}

} // namespace

int main() noexcept {
    test_ordinary_aliases();
    test_owned_data_and_forwarded_operations();
    test_resource_facades();
    test_nested_frontend_backend_facade();
    test_token_frontend_backend_facades();
    test_integer_identity_frontend();
    test_ordinary_frontend_backend<SmallData>();
    test_ordinary_frontend_backend<CompositeData>();
    std::printf("Reference values: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
