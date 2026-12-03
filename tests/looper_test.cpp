#include <backend/contracts/backend.hpp>
#include <backend/ndk/os/looper.hpp>
#include <sdk/os/looper.hpp>

#include <array>
#include <chrono>
#include <climits>
#include <concepts>
#include <cstdio>
#include <optional>
#include <thread>
#include <type_traits>
#include <utility>
#include <variant>

#include <fcntl.h>
#include <unistd.h>

struct ALooper {
    struct Registration {
        int descriptor = -1;
        int identifier = 0;
        int events = 0;
        ALooper_callbackFunc callback = nullptr;
        void* data = nullptr;
    };
    int references = 0;
    int options = 0;
    std::array<Registration, 8> registrations{};
};

namespace fixture {

inline int checks = 0;
inline int failures = 0;
inline std::array<ALooper, 4> loopers{};
inline std::size_t allocated = 0;
inline thread_local ALooper* current = nullptr;
inline bool fail_prepare = false;
inline int prepare_calls = 0;
inline int acquire_calls = 0;
inline int release_calls = 0;
inline int add_calls = 0;
inline int remove_calls = 0;
inline int poll_calls = 0;
inline int wake_calls = 0;
inline int last_timeout = 0;
inline int last_options = 0;
inline ALooper* last_woken = nullptr;
inline std::optional<int> add_result;
inline std::optional<int> remove_result;
inline int poll_result = ALOOPER_POLL_TIMEOUT;
inline int poll_descriptor = -1;
inline int poll_events = 0;
inline void* poll_data = nullptr;

void check(bool passed, const char* description) noexcept {
    ++checks;
    if (!passed) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", description);
    }
}

void reset() noexcept {
    for (std::size_t index = 0; index < allocated; ++index) {
        check(loopers[index].references == (current == &loopers[index] ? 1 : 0),
              "fixture teardown leaves only the thread's Looper reference");
    }
    current = nullptr;
    loopers = {};
    allocated = 0;
    fail_prepare = false;
    prepare_calls = acquire_calls = release_calls = 0;
    add_calls = remove_calls = poll_calls = wake_calls = 0;
    last_timeout = last_options = 0;
    last_woken = nullptr;
    add_result.reset();
    remove_result.reset();
    poll_result = ALOOPER_POLL_TIMEOUT;
    poll_descriptor = -1;
    poll_events = 0;
    poll_data = nullptr;
}

ALooper::Registration* registration(ALooper* looper, int descriptor) noexcept {
    for (auto& item : looper->registrations) {
        if (item.descriptor == descriptor) return &item;
    }
    return nullptr;
}

} // namespace fixture

extern "C" {

ALooper* ALooper_forThread() noexcept { return fixture::current; }

ALooper* ALooper_prepare(int options) noexcept {
    ++fixture::prepare_calls;
    fixture::last_options = options;
    if (fixture::fail_prepare) return nullptr;
    if (!fixture::current) {
        if (fixture::allocated == fixture::loopers.size()) return nullptr;
        fixture::current = &fixture::loopers[fixture::allocated++];
        fixture::current->references = 1; // Android retains its thread association.
        fixture::current->options = options;
    }
    return fixture::current;
}

void ALooper_acquire(ALooper* looper) noexcept {
    fixture::check(looper && looper->references > 0, "acquire receives a live Looper");
    if (!looper) return;
    ++fixture::acquire_calls;
    ++looper->references;
}

void ALooper_release(ALooper* looper) noexcept {
    fixture::check(looper && looper->references > 0, "release receives a live Looper");
    if (!looper) return;
    ++fixture::release_calls;
    --looper->references;
}

int ALooper_addFd(ALooper* looper, int descriptor, int identifier, int events,
                 ALooper_callbackFunc callback, void* data) noexcept {
    ++fixture::add_calls;
    if (fixture::add_result) return *fixture::add_result;
    if (!looper || descriptor < 0 || identifier < 0 || callback ||
        (looper->options & ALOOPER_PREPARE_ALLOW_NON_CALLBACKS) == 0) return -1;
    auto* item = fixture::registration(looper, descriptor);
    if (!item) item = fixture::registration(looper, -1);
    if (!item) return -1;
    *item = {descriptor, identifier, events, callback, data};
    return 1;
}

int ALooper_removeFd(ALooper* looper, int descriptor) noexcept {
    ++fixture::remove_calls;
    if (fixture::remove_result) return *fixture::remove_result;
    if (!looper || descriptor < 0) return -1;
    auto* item = fixture::registration(looper, descriptor);
    if (!item) return 0;
    *item = {};
    return 1;
}

int ALooper_pollOnce(int timeout_ms, int* descriptor, int* events, void** data) noexcept {
    ++fixture::poll_calls;
    fixture::last_timeout = timeout_ms;
    if (descriptor) *descriptor = fixture::poll_result >= 0 ? fixture::poll_descriptor : -1;
    if (events) *events = fixture::poll_result >= 0 ? fixture::poll_events : 0;
    if (data) *data = fixture::poll_result >= 0 ? fixture::poll_data : nullptr;
    return fixture::current ? fixture::poll_result : ALOOPER_POLL_ERROR;
}

void ALooper_wake(ALooper* looper) noexcept {
    ++fixture::wake_calls;
    fixture::last_woken = looper;
}

} // extern "C"

namespace {

using Native = backend::ndk::os::Looper;
using Loop = sdk::os::Looper<>;
using namespace std::chrono_literals;

struct LooperAndInvalidAudio {
    using Looper = Native;
    using Audio = int;
};

template<class T>
concept ExposesNativeHandle = requires(const T& value) { value.native_handle(); };

template<class T>
concept ReexportsError = requires { typename T::Error; };

static_assert(backend::contracts::Backend<testing::looper::Provider>);
static_assert(backend::contracts::Backend<LooperAndInvalidAudio>);
static_assert(core::Reference<Native>);
static_assert(core::Reference<Loop>);
static_assert(core::Reference<sdk::os::Looper<LooperAndInvalidAudio>>);
static_assert(sizeof(Loop) == sizeof(Native));
static_assert(sizeof(Native) == sizeof(ALooper*));
static_assert(!ExposesNativeHandle<Loop>);
static_assert(!ReexportsError<Loop>);
static_assert(!std::is_default_constructible_v<Native::PrepareMode>);
static_assert(!std::is_constructible_v<Native::PrepareMode, int>);
static_assert(!std::is_convertible_v<Native::PrepareMode, int>);
static_assert(!std::is_default_constructible_v<Native::Status>);
static_assert(!std::is_constructible_v<Native::Status, int>);
static_assert(!std::is_convertible_v<Native::Status, int>);
static_assert(!std::is_constructible_v<Native::Events, int>);
static_assert(!std::is_convertible_v<Native::Events, int>);
static_assert(std::same_as<decltype(std::declval<const Loop&>().poll_once()),
                           std::expected<Native::PollResult, Native::Error>>);

template<class Result>
void check_error(const Result& result, Native::Status code,
                 std::optional<int> native, const char* description) noexcept {
    fixture::check(!result, description);
    if (!result) {
        fixture::check(result.error().code == code, "error preserves typed status");
        fixture::check(result.error().native_result == native,
                       "error preserves optional native result");
    }
}

void empty_views() noexcept {
    fixture::reset();
    Native native;
    Loop view;
    fixture::check(!native.valid() && !view.valid(), "default views are empty");
    fixture::check(!Native::current().valid() && !Loop::current().valid(),
                   "current returns an empty borrow before prepare");
    fixture::check(!native.is_current_thread() && !view.is_current_thread(),
                   "empty view is not the calling thread's Looper");
    native.release();
    view.release();
    core::owned<Loop> empty;
    auto copy = empty;
    copy = empty;
    fixture::check(fixture::acquire_calls == 0 && fixture::release_calls == 0,
                   "empty cleanup and owning copies do not call native refcount APIs");
    check_error(view.wake(), Native::Status::invalid_state(), std::nullopt,
                "empty wake is rejected");
    check_error(view.retain(), Native::Status::invalid_state(), std::nullopt,
                "an empty borrow cannot create an owning reference");
    check_error(view.add_fd(1, 0, Native::Events::input(), nullptr),
                Native::Status::invalid_state(), std::nullopt, "empty registration is rejected");
    check_error(view.remove_fd(1), Native::Status::invalid_state(), std::nullopt,
                "empty removal is rejected");
    check_error(view.poll_once(0ms), Native::Status::invalid_state(), std::nullopt,
                "empty poll is rejected");
    fixture::check(fixture::wake_calls == 0 && fixture::add_calls == 0 &&
                   fixture::remove_calls == 0 && fixture::poll_calls == 0,
                   "empty operations never call native APIs");
}

void reference_ownership() noexcept {
    fixture::reset();
    auto prepared = Loop::prepare();
    fixture::check(prepared.has_value(), "prepare returns an owner");
    if (!prepared) return;
    auto* native = fixture::current;
    fixture::check(fixture::last_options == ALOOPER_PREPARE_ALLOW_NON_CALLBACKS,
                   "frontend defaults to non-callback descriptor polling");
    fixture::check(native->references == 2 && fixture::acquire_calls == 1,
                   "prepared owner acquires a reference independent of thread association");
    auto borrowed = prepared->get();
    auto copied_borrow = borrowed;
    fixture::check(copied_borrow.valid() && copied_borrow.is_current_thread(),
                   "copied borrow preserves Looper identity");
    fixture::check(Loop::current().valid() && native->references == 2,
                   "current and ordinary view copies never acquire");
    {
        auto copied_owner = *prepared;
        fixture::check(native->references == 3, "owning copy acquires a reference");
        auto moved_owner = std::move(copied_owner);
        fixture::check(!copied_owner.get().valid() && moved_owner.get().valid() &&
                       native->references == 3, "owning move transfers without retaining");
        const int before_acquires = fixture::acquire_calls;
        const int before_releases = fixture::release_calls;
        moved_owner = *prepared;
        fixture::check(native->references == 3 &&
                       fixture::acquire_calls == before_acquires + 1 &&
                       fixture::release_calls == before_releases + 1,
                       "assignment between owners of one native object retains then releases");
        auto* same_owner = &moved_owner;
        moved_owner = *same_owner;
        fixture::check(native->references == 3, "owning self-assignment preserves the reference");
        moved_owner.reset();
        moved_owner.reset();
        fixture::check(native->references == 2, "reset releases exactly once");
    }
    auto again = Native::prepare(Native::PrepareMode::callbacks_only());
    fixture::check(again.has_value() && native->references == 3 && fixture::allocated == 1,
                   "preparing an existing thread Looper acquires another owner");
    if (again) again->reset();
    auto transferred = prepared->detach();
    fixture::check(!prepared->get().valid() && native->references == 2,
                   "detach transfers the obligation without releasing");
    transferred.release();
    transferred.release();
    fixture::check(native->references == 1 && fixture::acquire_calls == fixture::release_calls,
                   "all owners release while the thread association remains alive");
    {
        auto retained = Loop::current().retain();
        fixture::check(retained.has_value() && native->references == 2,
                       "retaining a borrowed current Looper creates an independent owner");
    }
    fixture::check(native->references == 1 && fixture::acquire_calls == fixture::release_calls,
                   "retained borrow releases exactly its acquired reference");
}

void prepare_failure_and_modes() noexcept {
    fixture::reset();
    fixture::fail_prepare = true;
    check_error(Loop::prepare(), Native::Status::native_failure(), std::nullopt,
                "native prepare failure is recoverable");
    fixture::check(fixture::acquire_calls == 0, "null prepare result is never acquired");
    fixture::fail_prepare = false;
    auto prepared = Native::prepare(Native::PrepareMode::callbacks_only());
    fixture::check(prepared.has_value() && fixture::last_options == 0,
                   "callback-only prepare maps to the native option");
    if (!prepared) return;
    check_error(Loop::current().add_fd(12, 1, Native::Events::input(), nullptr),
                Native::Status::native_failure(), -1,
                "existing callback-only Looper honestly rejects non-callback registration");
}

void descriptor_registration() noexcept {
    fixture::reset();
    auto prepared = Loop::prepare();
    fixture::check(prepared.has_value(), "descriptor fixture prepares");
    if (!prepared) return;
    auto view = prepared->get();
    int first_data = 12;
    int second_data = 34;
    auto added = view.add_fd(17, 0, Native::Events::input() | Native::Events::output(), &first_data);
    fixture::check(added.has_value(), "identifier zero and combined interests are accepted");
    auto* record = fixture::registration(fixture::current, 17);
    fixture::check(record && record->identifier == 0 && record->data == &first_data &&
                   record->events == (ALOOPER_EVENT_INPUT | ALOOPER_EVENT_OUTPUT) &&
                   record->callback == nullptr,
                   "native registration preserves descriptor, identifier, events and borrowed data");
    fixture::check(view.add_fd(17, 9, Native::Events::output(), &second_data).has_value(),
                   "same descriptor registration can be replaced");
    record = fixture::registration(fixture::current, 17);
    fixture::check(record && record->identifier == 9 && record->data == &second_data,
                   "replacement updates identity and userdata");
    auto removed = view.remove_fd(17);
    fixture::check(removed && *removed, "remove reports a registration was present");
    auto absent = view.remove_fd(17);
    fixture::check(absent && !*absent, "remove distinguishes an absent descriptor");
    for (int native_result : {-1, -86, 0, 2}) {
        fixture::add_result = native_result;
        check_error(view.add_fd(17, 0, Native::Events::input(), nullptr),
                    Native::Status::native_failure(), native_result,
                    "unexpected add result is preserved as a native failure");
    }
    fixture::add_result.reset();
    for (int native_result : {-1, -87, 2}) {
        fixture::remove_result = native_result;
        check_error(view.remove_fd(17), Native::Status::native_failure(), native_result,
                    "unexpected remove result is preserved as a native failure");
    }
    fixture::remove_result.reset();
}

void frontend_validation() noexcept {
    fixture::reset();
    auto prepared = Loop::prepare();
    fixture::check(prepared.has_value(), "validation fixture prepares");
    if (!prepared) return;
    auto view = prepared->get();
    for (auto events : {Native::Events::none(), Native::Events::error(),
                        Native::Events::hangup(), Native::Events::invalid(),
                        Native::Events::input() | Native::Events::error()}) {
        check_error(view.add_fd(3, 0, events, nullptr), Native::Status::invalid_argument(),
                    std::nullopt, "frontend rejects empty or result-only requested event flags");
    }
    check_error(view.add_fd(-1, 0, Native::Events::input(), nullptr),
                Native::Status::invalid_argument(), std::nullopt, "negative descriptor is rejected");
    check_error(view.add_fd(3, -1, Native::Events::input(), nullptr),
                Native::Status::invalid_argument(), std::nullopt, "negative identifier is rejected");
    check_error(view.remove_fd(-1), Native::Status::invalid_argument(), std::nullopt,
                "negative removal descriptor is rejected");
    check_error(view.poll_once(-1ms), Native::Status::invalid_argument(), std::nullopt,
                "negative duration is not silently converted to an infinite wait");
    check_error(view.poll_once(std::chrono::milliseconds{static_cast<long long>(INT_MAX) + 1}),
                Native::Status::invalid_argument(), std::nullopt,
                "duration exceeding native range is rejected before narrowing");
    fixture::check(fixture::add_calls == 0 && fixture::remove_calls == 0 && fixture::poll_calls == 0,
                   "frontend validation rejects without native side effects");
    fixture::check(view.poll_once().has_value() && fixture::last_timeout == -1,
                   "absent duration maps to indefinite native wait");
    fixture::check(view.poll_once(0ms).has_value() && fixture::last_timeout == 0,
                   "zero duration maps to nonblocking poll");
    fixture::check(view.poll_once(std::chrono::milliseconds{INT_MAX}).has_value() &&
                   fixture::last_timeout == INT_MAX, "maximum native timeout remains exact");
}

void poll_outcomes() noexcept {
    fixture::reset();
    auto prepared = Loop::prepare();
    fixture::check(prepared.has_value(), "poll fixture prepares");
    if (!prepared) return;
    auto view = prepared->get();
    fixture::poll_result = ALOOPER_POLL_WAKE;
    auto wake = view.poll_once(25ms);
    fixture::check(wake && std::holds_alternative<Native::Wake>(*wake), "wake has its own result alternative");
    fixture::poll_result = ALOOPER_POLL_TIMEOUT;
    auto timeout = view.poll_once(25ms);
    fixture::check(timeout && std::holds_alternative<Native::Timeout>(*timeout),
                   "timeout is a successful poll outcome");
    fixture::poll_result = ALOOPER_POLL_CALLBACK;
    const int before_callbacks = fixture::poll_calls;
    auto callbacks = view.poll_once(25ms);
    fixture::check(callbacks && std::holds_alternative<Native::Callbacks>(*callbacks) &&
                   fixture::poll_calls == before_callbacks + 1,
                   "callbacks are returned without an internal retry that could ignore cancellation");
    int data = 42;
    fixture::poll_result = 0;
    fixture::poll_descriptor = 18;
    fixture::poll_events = ALOOPER_EVENT_INPUT | ALOOPER_EVENT_OUTPUT |
        ALOOPER_EVENT_ERROR | ALOOPER_EVENT_HANGUP | ALOOPER_EVENT_INVALID | (1 << 12);
    fixture::poll_data = &data;
    fixture::check(view.wake().has_value(), "wake can precede another kind of poll outcome");
    auto ready = view.poll_once(25ms);
    fixture::check(ready && std::holds_alternative<Native::DescriptorEvent>(*ready),
                   "zero is a descriptor identifier even when a wake was also pending");
    if (ready && std::holds_alternative<Native::DescriptorEvent>(*ready)) {
        const auto& event = std::get<Native::DescriptorEvent>(*ready);
        fixture::check(event.identifier == 0 && event.descriptor == 18 && event.data == &data,
                       "ready event preserves identifier, descriptor and borrowed data");
        fixture::check(event.events.native_bits() == fixture::poll_events,
                       "unknown native event bits survive for diagnostics");
        for (auto flag : {Native::Events::input(), Native::Events::output(), Native::Events::error(),
                          Native::Events::hangup(), Native::Events::invalid()}) {
            fixture::check(event.events.contains(flag), "ready event preserves all native result flags");
        }
        const int previous_adds = fixture::add_calls;
        check_error(view.add_fd(18, 0, event.events, &data), Native::Status::invalid_argument(),
                    std::nullopt, "received result-only and unknown bits cannot be used as registration interests");
        fixture::check(fixture::add_calls == previous_adds,
                       "invalid returned event flags are rejected before native registration");
    }
    for (int result : {ALOOPER_POLL_ERROR, -93}) {
        fixture::poll_result = result;
        check_error(view.poll_once(0ms), Native::Status::native_failure(), result,
                    "known and unknown negative poll failures preserve their native result");
    }
}

void borrowed_descriptor_lifetime() noexcept {
    fixture::reset();
    auto prepared = Loop::prepare();
    fixture::check(prepared.has_value(), "descriptor lifetime fixture prepares");
    if (!prepared) return;
    int descriptors[2] = {-1, -1};
    const bool opened = pipe(descriptors) == 0;
    fixture::check(opened, "descriptor lifetime fixture creates a real pipe");
    if (!opened) return;
    auto view = prepared->get();
    fixture::check(view.add_fd(descriptors[0], 7, Native::Events::input(), nullptr).has_value(),
                   "registration accepts a borrowed pipe descriptor");
    auto removed = view.remove_fd(descriptors[0]);
    fixture::check(removed && *removed && fcntl(descriptors[0], F_GETFD) >= 0,
                   "removing a registration does not close its borrowed descriptor");
    fixture::check(view.add_fd(descriptors[0], 7, Native::Events::input(), nullptr).has_value(),
                   "removed borrowed descriptor remains reusable");
    prepared->reset();
    fixture::check(fcntl(descriptors[0], F_GETFD) >= 0,
                   "releasing the Looper owner does not close a borrowed descriptor");
    auto final_removal = Loop::current().remove_fd(descriptors[0]);
    fixture::check(final_removal && *final_removal,
                   "thread-associated Looper can unregister before the caller closes its descriptor");
    static_cast<void>(close(descriptors[0]));
    static_cast<void>(close(descriptors[1]));
}

void cross_thread_operations() noexcept {
    fixture::reset();
    auto prepared = Loop::prepare();
    fixture::check(prepared.has_value(), "thread fixture prepares");
    if (!prepared) return;
    auto view = prepared->get();
    auto* native = fixture::current;
    std::thread worker([view, native]() noexcept {
        fixture::check(!Loop::current().valid() && !view.is_current_thread(),
                       "another thread has an independent Looper association");
        check_error(view.poll_once(0ms), Native::Status::wrong_thread(), std::nullopt,
                    "poll cannot silently use a different thread's Looper");
        fixture::check(view.wake().has_value() && fixture::last_woken == native,
                       "a retained Looper can be woken from another thread");
        fixture::check(view.add_fd(29, 5, Native::Events::input(), nullptr).has_value(),
                       "descriptor registration may run on another thread");
        auto removed = view.remove_fd(29);
        fixture::check(removed && *removed, "descriptor removal may run on another thread");
    });
    worker.join();
    fixture::check(fixture::poll_calls == 0 && fixture::wake_calls == 1,
                   "cross-thread polling is rejected before the native poll");
    fixture::check(view.is_current_thread() && native->references == 2,
                   "cross-thread borrowed calls do not transfer or acquire ownership");
}

} // namespace

int main() noexcept {
    empty_views();
    reference_ownership();
    prepare_failure_and_modes();
    descriptor_registration();
    frontend_validation();
    poll_outcomes();
    borrowed_descriptor_lifetime();
    cross_thread_operations();
    fixture::reset();
    std::printf("Looper host fixture: %d checks, %d failures\n", fixture::checks, fixture::failures);
    return fixture::failures == 0 ? 0 : 1;
}
