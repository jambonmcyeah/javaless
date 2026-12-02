#include <javaless/core/ref.hpp>

#include <array>
#include <cstdio>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace reference_test {

class NativeFrontend;

class JAVALESS_TRIVIAL_ABI NativeOwner final {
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
    template<class> friend class javaless::ref;
    friend class NativeFrontend;
    NativeOwner(javaless::detail::BorrowedReferenceTag, const NativeOwner& owner) noexcept
        : native_(owner.native_) {}
    int* native_;
};

// The frontend owns its selected backend by value. Both are real objects, and
// borrowing constructs both layers through narrowly permitted constructors.
class JAVALESS_TRIVIAL_ABI NativeFrontend final {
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
    template<class> friend class javaless::ref;
    NativeFrontend(javaless::detail::BorrowedReferenceTag tag,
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

} // namespace reference_test

namespace javaless {
template<>
inline constexpr bool enable_resource_ref<reference_test::NativeOwner> = true;
template<>
inline constexpr bool enable_resource_ref<reference_test::NativeFrontend> = true;
} // namespace javaless

namespace {

using javaless::ref;
using reference_test::NativeOwner;
using reference_test::NativeFrontend;

template<class T>
concept ReleasesThroughBorrow = requires(T& value) { value->release(); };

template<class T>
concept CanAssignInteger = requires(T& value) { value = 1; };

static_assert(sizeof(ref<int>) == sizeof(int*));
static_assert(sizeof(ref<std::string>) == sizeof(std::string*));
static_assert(sizeof(ref<NativeOwner>) == sizeof(int*));
static_assert(sizeof(ref<const NativeOwner>) == sizeof(int*));
static_assert(javaless::ResourceReferenceOwner<NativeOwner>);
static_assert(javaless::ResourceReferenceOwner<const NativeOwner>);
static_assert(javaless::ResourceReferenceOwner<NativeFrontend>);
static_assert(!javaless::ResourceReferenceOwner<std::string>);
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

} // namespace

int main() noexcept {
    test_ordinary_aliases();
    test_owned_data_and_forwarded_operations();
    test_resource_facades();
    test_nested_frontend_backend_facade();
    std::printf("Reference values: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
