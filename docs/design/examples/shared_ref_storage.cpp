// Standalone design experiment; intentionally not a build target.
// Compile with Clang 21, -std=c++23, and -Iinclude.
#include <javaless/core/ref.hpp>

#include <array>
#include <cstdio>
#include <memory>
#include <utility>

namespace reference_test {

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


} // namespace reference_test

template<class Derived, class Component>
class [[clang::trivial_abi]] WrappedOwner {
public:
    static constexpr bool enable_resource_ref = jl::ResourceReferenceOwner<Component>;

    explicit WrappedOwner(jl::borrowed<Derived> source) noexcept
        requires jl::ResourceReferenceOwner<Component>
        : backend_(source(static_cast<Component Derived::*>(&WrappedOwner::backend_))) {}

protected:
    template<class... Args>
        requires std::constructible_from<Component, Args...>
    explicit WrappedOwner(std::in_place_t, Args&&... args) noexcept
        : backend_(std::forward<Args>(args)...) {}

    explicit WrappedOwner(Component&& component) noexcept : backend_(std::move(component)) {}
    WrappedOwner(const WrappedOwner&) noexcept = delete;
    WrappedOwner& operator=(const WrappedOwner&) noexcept = delete;
    WrappedOwner(WrappedOwner&&) noexcept = default;
    WrappedOwner& operator=(WrappedOwner&&) noexcept = default;
    ~WrappedOwner() noexcept = default;

    Component backend_;
};

template<class Component>
class WrappedFrontend final
    : public WrappedOwner<WrappedFrontend<Component>, Component> {
    using Base = WrappedOwner<WrappedFrontend, Component>;

public:
    using Base::Base;

    template<class Value>
        requires std::constructible_from<Component, Value>
    explicit WrappedFrontend(Value value) noexcept : Base(std::in_place, value) {}

    [[nodiscard]] int value() const noexcept { return this->backend_.value(); }
    void set_value(int value) const noexcept { this->backend_.set_value(value); }
};

using ResourceFrontend = WrappedFrontend<reference_test::TokenOwner>;
using SmallFrontend = WrappedFrontend<reference_test::SmallData>;
using DataFrontend = WrappedFrontend<reference_test::CompositeData>;

static_assert(jl::ResourceReferenceOwner<ResourceFrontend>);
static_assert(std::is_standard_layout_v<ResourceFrontend>);
static_assert(__is_trivially_relocatable(ResourceFrontend));
static_assert(sizeof(ResourceFrontend) == sizeof(int*));
static_assert(sizeof(jl::ref<ResourceFrontend>) == sizeof(int*));
static_assert(std::is_nothrow_constructible_v<ResourceFrontend, jl::borrowed<ResourceFrontend>>);
static_assert(!std::is_constructible_v<ResourceFrontend, reference_test::TokenOwner&&>);
static_assert(!std::is_constructible_v<ResourceFrontend, std::in_place_t, int*>);
static_assert(!std::is_copy_constructible_v<ResourceFrontend>);
static_assert(std::is_nothrow_move_constructible_v<ResourceFrontend>);
static_assert(std::is_nothrow_destructible_v<ResourceFrontend>);
static_assert(!jl::ResourceReferenceOwner<SmallFrontend>);
static_assert(!jl::ResourceReferenceOwner<DataFrontend>);
static_assert(!__is_trivially_relocatable(DataFrontend));
static_assert(sizeof(jl::ref<SmallFrontend>) == sizeof(void*));
static_assert(sizeof(jl::ref<DataFrontend>) == sizeof(void*));
static_assert(std::is_same_v<decltype(std::declval<jl::ref<DataFrontend>>().get()), DataFrontend&>);
static_assert(!std::is_constructible_v<DataFrontend, jl::borrowed<DataFrontend>>);

extern "C" {
[[clang::noinline]] int wrapped_resource_read(jl::ref<const ResourceFrontend> value) noexcept {
    return value->value();
}
[[clang::noinline]] int raw_pointer_read(int* value) noexcept { return *value; }
[[clang::noinline]] int wrapped_small_read(jl::ref<const SmallFrontend> value) noexcept {
    return value->value();
}
[[clang::noinline]] int actual_small_read(const SmallFrontend& value) noexcept { return value.value(); }
[[clang::noinline]] int wrapped_data_read(jl::ref<const DataFrontend> value) noexcept {
    return value->value();
}
[[clang::noinline]] int actual_data_read(const DataFrontend& value) noexcept { return value.value(); }
int wrapped_resource_call(const ResourceFrontend& value) noexcept { return wrapped_resource_read(value); }
int raw_pointer_call(int* const& value) noexcept { return raw_pointer_read(value); }
int wrapped_small_call(const SmallFrontend& value) noexcept { return wrapped_small_read(value); }
int actual_small_call(const SmallFrontend& value) noexcept { return actual_small_read(value); }
int wrapped_data_call(const DataFrontend& value) noexcept { return wrapped_data_read(value); }
int actual_data_call(const DataFrontend& value) noexcept { return actual_data_read(value); }
}

int main() noexcept {
    int native = 7;
    reference_test::TokenOwner::moves = 0;
    reference_test::TokenOwner::releases = 0;
    {
        ResourceFrontend owner(&native);
        {
            jl::ref borrowed = owner;
            jl::ref copied = borrowed;
            jl::ref moved = std::move(copied);
            jl::ref<const ResourceFrontend> immutable = borrowed;
            moved->set_value(53);
            if (owner.value() != 53 || copied->value() != 53 || immutable->value() != 53 ||
                reference_test::TokenOwner::moves != 0 || reference_test::TokenOwner::releases != 0 ||
                std::addressof(borrowed.get()) == &owner) return 1;
        }
        if (reference_test::TokenOwner::releases != 0) return 2;
    }
    if (reference_test::TokenOwner::releases != 1) return 3;

    reference_test::CompositeData::moves = 0;
    reference_test::CompositeData::destructions = 0;
    {
        DataFrontend owner(19);
        {
            jl::ref borrowed = owner;
            jl::ref copied = borrowed;
            jl::ref moved = std::move(copied);
            jl::ref<const DataFrontend> immutable = borrowed;
            moved->set_value(71);
            if (owner.value() != 71 || copied->value() != 71 || immutable->value() != 71 ||
                std::addressof(borrowed.get()) != &owner || std::addressof(moved.get()) != &owner ||
                std::addressof(immutable.get()) != &owner || reference_test::CompositeData::moves != 0 ||
                reference_test::CompositeData::destructions != 0) return 4;
        }
        if (reference_test::CompositeData::destructions != 0) return 5;
    }
    if (reference_test::CompositeData::destructions != 1) return 6;
    std::puts("Wrapper-base prototype: resource and ordinary ownership checks passed");
    return 0;
}
