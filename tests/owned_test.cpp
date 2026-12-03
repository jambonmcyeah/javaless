#include <core/owned.hpp>

#include <array>
#include <cstdio>
#include <expected>
#include <type_traits>
#include <utility>

namespace {

int checks{};
int failures{};

void expect(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

struct Resource {
    int identity{};
    int owners{1};
    int releases{};
    int retains{};
    int invalid_releases{};
    void (*on_release)(void*) noexcept{};
    void* context{};
};

class UniqueView {
public:
    constexpr UniqueView() noexcept = default;
    explicit constexpr UniqueView(Resource* resource) noexcept : resource_(resource) {}

    [[nodiscard]] constexpr Resource* identity() const noexcept { return resource_; }

    void release() noexcept {
        if (auto* resource = std::exchange(resource_, nullptr)) {
            ++resource->releases;
            if (--resource->owners < 0) ++resource->invalid_releases;
            if (resource->on_release) resource->on_release(resource->context);
        }
    }

    // This declaration must remain valid before UniqueView is complete.
    [[nodiscard]] static std::expected<core::owned<UniqueView>, int>
    acquire(Resource* resource) noexcept;

private:
    Resource* resource_{};
};

std::expected<core::owned<UniqueView>, int> UniqueView::acquire(Resource* resource) noexcept {
    if (!resource) return std::unexpected(1);
    return core::owned<UniqueView>::adopt(UniqueView(resource));
}

class SharedView {
public:
    static inline int copy_calls{};
    static inline int copy_assign_calls{};
    static inline int nonempty_copy_destinations{};

    constexpr SharedView() noexcept = default;
    explicit constexpr SharedView(Resource* resource) noexcept : resource_(resource) {}

    [[nodiscard]] constexpr Resource* identity() const noexcept { return resource_; }

    void release() noexcept {
        UniqueView(resource_).release();
        resource_ = nullptr;
    }

    void copy(SharedView& source) noexcept {
        ++copy_calls;
        if (resource_) ++nonempty_copy_destinations;
        resource_ = retain(source.resource_);
        source.resource_ = nullptr; // Mutating the local source view cannot change its owner.
    }

    void copy_assign(SharedView& source) noexcept {
        ++copy_assign_calls;
        Resource* incoming = retain(source.resource_);
        release();
        resource_ = incoming;
        source.resource_ = nullptr;
    }

private:
    [[nodiscard]] static Resource* retain(Resource* resource) noexcept {
        if (resource) {
            ++resource->owners;
            ++resource->retains;
        }
        return resource;
    }

    Resource* resource_{};
};

struct CopyOnlyView {
    int identity{};
    constexpr void release() noexcept { identity = 0; }
    constexpr void copy(CopyOnlyView& source) noexcept { identity = source.identity; }
};

struct AssignOnlyView {
    int identity{};
    constexpr void release() noexcept { identity = 0; }
    constexpr void copy_assign(AssignOnlyView& source) noexcept { identity = source.identity; }
};

// These declarations model incompatible third-party hooks; they never throw or
// run. A potentially throwing/fallible hook cannot implement language copying.
struct ThrowingHooksView {
    void release() noexcept;
    void copy(ThrowingHooksView&) noexcept(false);
    void copy_assign(ThrowingHooksView&) noexcept(false);
};

struct FallibleHooksView {
    void release() noexcept;
    std::expected<void, int> copy(FallibleHooksView&) noexcept;
    std::expected<void, int> copy_assign(FallibleHooksView&) noexcept;
};

struct WideView {
    Resource* resource{};
    std::array<int, 3> metadata{};
    void release() noexcept {
        UniqueView(std::exchange(resource, nullptr)).release();
        metadata = {};
    }
};

struct AddressView {
    Resource* resource{};
    void release() noexcept { UniqueView(std::exchange(resource, nullptr)).release(); }
    [[nodiscard]] AddressView* operator&() noexcept { return nullptr; }
    [[nodiscard]] const AddressView* operator&() const noexcept { return nullptr; }
};

struct ConstexprView {
    int identity{};
    constexpr void release() noexcept { identity = 0; }
};

struct NoRelease {};
struct InvalidRelease { int release() noexcept; };
struct NontrivialDestructor { ~NontrivialDestructor() noexcept {} void release() noexcept; };
struct NontrivialCopy {
    NontrivialCopy() noexcept = default;
    NontrivialCopy(const NontrivialCopy&) noexcept {}
    void release() noexcept;
};
struct Incomplete;

template<class T>
concept CanGet = requires(T&& value) { std::forward<T>(value).get(); };

template<class T>
concept CanArrow = requires(T&& value) { std::forward<T>(value).operator->(); };

template<class T>
concept CanReleaseThroughArrow = requires(T& value) { value->release(); };

static_assert(core::Reference<UniqueView> && core::Reference<SharedView>);
static_assert(core::Reference<WideView> && core::Reference<AddressView>);
static_assert(!core::Reference<NoRelease> && !core::Reference<InvalidRelease>);
static_assert(!core::Reference<NontrivialDestructor> && !core::Reference<NontrivialCopy>);
static_assert(!core::Reference<Incomplete> && !core::Reference<int>);
static_assert(!core::Reference<const UniqueView> && !core::Reference<UniqueView&>);
static_assert(!core::Reference<volatile UniqueView>);
static_assert(!core::Reference<core::owned<UniqueView>>);

static_assert(!std::is_constructible_v<core::owned<UniqueView>, UniqueView>);
static_assert(!std::is_copy_constructible_v<core::owned<UniqueView>>);
static_assert(!std::is_copy_assignable_v<core::owned<UniqueView>>);
static_assert(std::is_nothrow_move_constructible_v<core::owned<UniqueView>>);
static_assert(std::is_nothrow_move_assignable_v<core::owned<UniqueView>>);
static_assert(std::is_nothrow_destructible_v<core::owned<UniqueView>>);
static_assert(std::is_nothrow_copy_constructible_v<core::owned<SharedView>>);
static_assert(std::is_nothrow_copy_assignable_v<core::owned<SharedView>>);
static_assert(std::is_copy_constructible_v<core::owned<CopyOnlyView>>);
static_assert(!std::is_copy_assignable_v<core::owned<CopyOnlyView>>);
static_assert(!std::is_copy_constructible_v<core::owned<AssignOnlyView>>);
static_assert(std::is_copy_assignable_v<core::owned<AssignOnlyView>>);
static_assert(!std::is_copy_constructible_v<core::owned<ThrowingHooksView>>);
static_assert(!std::is_copy_assignable_v<core::owned<ThrowingHooksView>>);
static_assert(!std::is_copy_constructible_v<core::owned<FallibleHooksView>>);
static_assert(!std::is_copy_assignable_v<core::owned<FallibleHooksView>>);

static_assert(CanGet<core::owned<UniqueView>&> && CanGet<const core::owned<UniqueView>&>);
static_assert(!CanGet<core::owned<UniqueView>> && !CanGet<const core::owned<UniqueView>>);
static_assert(CanArrow<core::owned<UniqueView>&> && CanArrow<const core::owned<UniqueView>&>);
static_assert(!CanArrow<core::owned<UniqueView>> && !CanArrow<const core::owned<UniqueView>>);
static_assert(!CanReleaseThroughArrow<core::owned<UniqueView>>);
static_assert(std::is_convertible_v<core::owned<UniqueView>&, UniqueView>);
static_assert(std::is_convertible_v<const core::owned<UniqueView>&, UniqueView>);
static_assert(!std::is_convertible_v<core::owned<UniqueView>, UniqueView>);
static_assert(!std::is_convertible_v<const core::owned<UniqueView>, UniqueView>);
static_assert(std::same_as<decltype(std::declval<core::owned<UniqueView>&>().operator->()), const UniqueView*>);

static_assert(sizeof(core::owned<UniqueView>) == sizeof(UniqueView));
static_assert(alignof(core::owned<UniqueView>) == alignof(UniqueView));
static_assert(sizeof(core::owned<WideView>) == sizeof(WideView));
static_assert(alignof(core::owned<WideView>) == alignof(WideView));
static_assert(sizeof(core::owned<ConstexprView>) == sizeof(int));

[[nodiscard]] constexpr bool constant_evaluation() noexcept {
    auto first = core::owned<ConstexprView>::adopt({42});
    auto second = std::move(first);
    auto detached = second.detach();
    bool valid = first.get().identity == 0 && second.get().identity == 0 && detached.identity == 42;
    detached.release();
    return valid && detached.identity == 0;
}

static_assert(constant_evaluation());

void test_unique_ownership() noexcept {
    Resource first{11};
    Resource second{22};
    {
        core::owned<UniqueView> empty;
        expect(empty.get().identity() == nullptr, "default owner is empty");
        empty.reset();
        expect(empty.get().identity() == nullptr, "empty reset is safe");

        auto owner = core::owned<UniqueView>::adopt(UniqueView(&first));
        expect(owner->identity() == &first, "adopt stores identity");
        expect(first.retains == 0 && first.releases == 0, "adopt does not acquire or release");
        UniqueView borrowed = owner;
        UniqueView copied = borrowed;
        expect(copied.identity() == &first, "ordinary view copy preserves identity");
        expect(first.retains == 0 && first.releases == 0, "borrowing has no ownership effects");
        copied = {};
        expect(owner.get().identity() == &first, "changing copied view does not replace owner");

        auto moved = std::move(owner);
        expect(owner.get().identity() == nullptr, "move constructor empties source");
        expect(moved.get().identity() == &first, "move constructor transfers identity");
        expect(first.releases == 0 && first.retains == 0, "move constructor does not touch resource");

        auto replacement = core::owned<UniqueView>::adopt(UniqueView(&second));
        replacement = std::move(moved);
        expect(second.releases == 1 && second.owners == 0, "move assignment releases previous resource");
        expect(moved.get().identity() == nullptr, "move assignment empties source");
        expect(replacement.get().identity() == &first, "move assignment stores transferred identity");
        auto& same = replacement;
        replacement = std::move(same);
        expect(replacement.get().identity() == &first && first.releases == 0, "self move preserves resource");

        UniqueView detached = replacement.detach();
        expect(replacement.get().identity() == nullptr, "detach empties owner");
        expect(detached.identity() == &first && first.releases == 0, "detach transfers without cleanup");
        empty = core::owned<UniqueView>::adopt(detached);
        expect(empty.get().identity() == &first, "detached ownership can be explicitly adopted");
    }
    expect(first.releases == 1 && first.owners == 0, "sole live owner releases once at destruction");
    expect(second.releases == 1, "moved and empty destructors do not double release");
    expect(first.invalid_releases == 0 && second.invalid_releases == 0, "unique ownership remains balanced");

    Resource third{33};
    {
        auto owner = core::owned<UniqueView>::adopt(UniqueView(&third));
        core::owned<UniqueView> empty;
        owner = std::move(empty);
        expect(owner.get().identity() == nullptr, "moving empty value replaces destination with empty");
        expect(third.releases == 1, "moving empty value still releases destination");
    }
    expect(third.releases == 1, "empty move assignment leaves safe destructor");
}

void test_shared_ownership() noexcept {
    Resource first{44};
    Resource second{55};
    SharedView::copy_calls = SharedView::copy_assign_calls = 0;
    SharedView::nonempty_copy_destinations = 0;
    {
        const auto source = core::owned<SharedView>::adopt(SharedView(&first));
        auto copy = source;
        expect(SharedView::copy_calls == 1, "copy constructor invokes copy hook once");
        expect(SharedView::nonempty_copy_destinations == 0, "copy hook starts with empty destination");
        expect(first.owners == 2 && first.retains == 1, "owning copy acquires a separate native reference");
        expect(source.get().identity() == &first, "copy hook mutation of source snapshot leaves const owner intact");
        SharedView borrowed = source;
        SharedView borrowed_copy = borrowed;
        expect(borrowed_copy.identity() == &first && first.retains == 1, "shared view copy still does not retain");

        auto destination = core::owned<SharedView>::adopt(SharedView(&second));
        destination = source;
        expect(SharedView::copy_assign_calls == 1, "copy assignment invokes copy_assign hook once");
        expect(second.releases == 1 && second.owners == 0, "copy_assign hook releases old destination");
        expect(first.owners == 3 && first.retains == 2, "copy_assign hook acquires source resource");
        expect(source.get().identity() == &first, "copy_assign hook cannot replace original source view");

        const auto& same = destination;
        destination = same;
        expect(SharedView::copy_assign_calls == 1 && first.retains == 2, "direct self copy skips hook");
        destination = copy;
        expect(SharedView::copy_assign_calls == 2, "distinct owners of same identity call copy_assign");
        expect(first.owners == 3 && first.retains == 3 && first.releases == 1,
               "same-resource copy_assign balances retain-before-release");

        auto moved = std::move(copy);
        expect(copy.get().identity() == nullptr && moved.get().identity() == &first, "shared owner moves without copy hook");
        expect(SharedView::copy_calls == 1 && first.retains == 3, "shared owner move does not retain");
        destination.reset();
        expect(destination.get().identity() == nullptr && first.owners == 2, "shared reset releases only its ownership");
        destination.reset();
        expect(first.owners == 2, "repeated reset is empty safe");
    }
    expect(first.owners == 0 && first.releases == 4, "shared owners release every acquired reference exactly once");
    expect(first.invalid_releases == 0 && second.invalid_releases == 0, "shared ownership stays balanced");

    core::owned<SharedView> empty;
    auto empty_copy = empty;
    expect(empty_copy.get().identity() == nullptr, "copy hook accepts empty source");
    empty_copy = empty;
    expect(empty_copy.get().identity() == nullptr, "copy_assign hook accepts empty destination and source");

    auto only_copy = core::owned<CopyOnlyView>::adopt({7});
    auto copied = only_copy;
    expect(copied.get().identity == 7, "copy hook alone enables construction");
    auto only_assign = core::owned<AssignOnlyView>::adopt({8});
    core::owned<AssignOnlyView> assigned;
    assigned = only_assign;
    expect(assigned.get().identity == 8, "copy_assign hook alone enables assignment");
}

void test_view_shapes_and_factories() noexcept {
    Resource first{66};
    {
        auto wide = core::owned<WideView>::adopt({&first, {1, 2, 3}});
        auto view = wide.get();
        expect(view.resource == &first && view.metadata[2] == 3, "multi-field view borrows all identity metadata");
        auto moved = std::move(wide);
        expect(wide.get().resource == nullptr && wide.get().metadata == std::array<int, 3>{},
               "multi-field moved-from state is default empty");
        expect(moved.get().metadata[1] == 2, "multi-field move preserves metadata");
    }
    expect(first.releases == 1, "multi-field owner cleans up once");

    Resource second{77};
    {
        auto address = core::owned<AddressView>::adopt({&second});
        expect(address.operator->() != nullptr && address->resource == &second,
               "arrow uses actual storage address despite overloaded unary address");
    }
    expect(second.releases == 1, "overloaded-address view remains a valid owner payload");

    Resource third{88};
    {
        auto result = UniqueView::acquire(&third);
        expect(result.has_value() && result->get().identity() == &third, "factory returns expected owner of Self");
        auto moved_result = std::move(result);
        expect(result->get().identity() == nullptr, "moving expected empties contained owner");
        expect(moved_result->get().identity() == &third, "moving expected preserves ownership");
    }
    expect(third.releases == 1, "expected owner cleans up once");
    auto failure = UniqueView::acquire(nullptr);
    expect(!failure && failure.error() == 1, "factory error has no resource to release");
}

void test_reset_publishes_empty() noexcept {
    struct Observation {
        const core::owned<UniqueView>* owner{};
        bool saw_empty{};
        int calls{};
    } observation;

    Resource resource{99};
    resource.context = &observation;
    resource.on_release = [](void* context) noexcept {
        auto& state = *static_cast<Observation*>(context);
        state.saw_empty = state.owner->get().identity() == nullptr;
        ++state.calls;
    };
    {
        auto owner = core::owned<UniqueView>::adopt(UniqueView(&resource));
        observation.owner = &owner;
        owner.reset();
        expect(observation.saw_empty && observation.calls == 1, "reset publishes empty owner before native cleanup");
    }
    expect(observation.calls == 1, "destruction after reset does not run cleanup twice");
}

void test_move_assignment_publishes_replacement() noexcept {
    struct Observation {
        core::owned<UniqueView>* destination{};
        const core::owned<UniqueView>* source{};
        Resource* incoming{};
        bool saw_replacement{};
        bool saw_empty_source{};
    } observation;

    Resource old_resource{111};
    Resource new_resource{222};
    old_resource.context = &observation;
    old_resource.on_release = [](void* context) noexcept {
        auto& state = *static_cast<Observation*>(context);
        state.saw_replacement = state.destination->get().identity() == state.incoming;
        state.saw_empty_source = state.source->get().identity() == nullptr;
        state.destination->reset();
    };
    {
        auto destination = core::owned<UniqueView>::adopt(UniqueView(&old_resource));
        auto source = core::owned<UniqueView>::adopt(UniqueView(&new_resource));
        observation = {&destination, &source, &new_resource};
        destination = std::move(source);
        expect(observation.saw_replacement && observation.saw_empty_source,
               "move assignment publishes new destination and empty source before old cleanup");
        expect(destination.get().identity() == nullptr,
               "move assignment does not overwrite a reentrant reset after cleanup");
        expect(old_resource.releases == 1 && new_resource.releases == 1,
               "reentrant reset releases old and replacement resources exactly once");
    }
    expect(old_resource.releases == 1 && new_resource.releases == 1,
           "reentrant move assignment leaves both owners safely empty");
}

} // namespace

int main() noexcept {
    test_unique_ownership();
    test_shared_ownership();
    test_view_shapes_and_factories();
    test_reset_publishes_empty();
    test_move_assignment_publishes_replacement();
    std::printf("Owned views: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
