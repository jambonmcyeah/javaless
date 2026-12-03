#include <backend/contracts/backend.hpp>
#include <sdk/view/input_channel.hpp>

#include <cstdio>
#include <expected>
#include <type_traits>
#include <variant>
#include <vector>

namespace {

using input_fake::Code;
using input_fake::Failure;
using input_fake::Native;
using input_fake::Record;
using input_fake::State;
using Channel = sdk::view::InputChannel<>;
struct ApplicationError { int identity; };
using ApplicationResult = std::expected<bool, ApplicationError>;

struct NonthrowingCallback {
    ApplicationResult operator()(const Record&) noexcept;
};
struct ThrowingCallback {
    ApplicationResult operator()(const Record&);
};
struct BoolCallback {
    bool operator()(const Record&) noexcept;
};
struct WrongValueCallback {
    std::expected<int, ApplicationError> operator()(const Record&) noexcept;
};
struct ThrowingError {
    ThrowingError(ThrowingError&&);
};
struct ThrowingErrorCallback {
    std::expected<bool, ThrowingError> operator()(const Record&) noexcept;
};

// Each fixture declares the exact seam it claims to provide. The concept is
// not allowed to infer missing associated names from incidental members.
struct MissingTypes {
    void release() noexcept;
};
struct ThrowingReceive {
    using Status = Code;
    using Error = Failure;
    using Event = Record;
    void release() noexcept;
    bool valid() const noexcept;
    int descriptor() const noexcept;
    std::string_view name() const noexcept;
    bool pending_acknowledgement() const noexcept;
    static std::expected<core::owned<ThrowingReceive>, Error> adopt_socket(int, std::string) noexcept;
    std::expected<std::optional<Event>, Error> receive() const;
    std::expected<void, Error> acknowledge(const Event&, bool) const noexcept;
    std::expected<bool, Error> flush_acknowledgement() const noexcept;
};
struct WrongStatus {
    static Code invalid_state() noexcept;
    static Code invalid_argument() noexcept;
    [[maybe_unused]] friend bool operator==(WrongStatus, WrongStatus) noexcept = default;
};

static_assert(backend::contracts::Backend<input_fake::Provider>);
static_assert(core::Reference<Channel>);
static_assert(sizeof(Channel) == sizeof(Native));
static_assert(!std::is_copy_constructible_v<core::owned<Channel>>);
static_assert(!backend::contracts::view::InputChannel::Component<MissingTypes>);
static_assert(!backend::contracts::view::InputChannel::Component<ThrowingReceive>);
static_assert(!backend::contracts::view::InputChannel::Status<WrongStatus>);
static_assert(backend::contracts::view::InputChannel::Callback<NonthrowingCallback, Record>);
static_assert(!backend::contracts::view::InputChannel::Callback<ThrowingCallback, Record>);
static_assert(!backend::contracts::view::InputChannel::Callback<BoolCallback, Record>);
static_assert(!backend::contracts::view::InputChannel::Callback<WrongValueCallback, Record>);
static_assert(!backend::contracts::view::InputChannel::Callback<ThrowingErrorCallback, Record>);

int checks = 0;
int failures = 0;
void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", description); }
}

void validation_and_identity() noexcept {
    const auto callback = [](const Record&) noexcept -> ApplicationResult { return true; };
    Channel empty;
    const auto invalid = empty.drain(callback);
    check(!invalid && invalid.error().index() == 0 &&
              std::get<0>(invalid.error()).code == Code::invalid_state(),
          "empty frontend creates exact selected status");
    State state;
    const Channel channel{Native{state}};
    auto copy = channel;
    check(copy.descriptor() == 99 && copy.name() == "fake provider", "borrowed copy keeps exact native identity");
    const auto zero = channel.drain(callback, 0);
    check(!zero && std::get<0>(zero.error()).code == Code::invalid_argument() && state.calls.empty(),
          "frontend rejects zero budget before any native operation");
    check(state.release_count == 0, "view copy does not retain or release");
    Native::adoption_state = &state;
    auto owner_result = Channel::adopt_socket(17, "selected factory");
    check(owner_result.has_value(), "frontend wraps the selected owned factory");
    if (!owner_result) return;
    auto owner = std::move(*owner_result);
    auto owner_copy = owner.get();
    check(owner_copy.descriptor() == 17 && owner_copy.name() == "selected factory", "factory preserves native arguments");
    auto moved = std::move(owner);
    check(!owner->valid() && moved->valid() && state.release_count == 0, "owner move transfers one obligation");
    moved.reset();
    check(state.release_count == 1 && !moved->valid(), "owner releases once and becomes empty");
}

void order_and_budget() noexcept {
    State state;
    state.events = {{81}, {82}, {83}};
    const Channel channel{Native{state}};
    const auto callback = [&](const Record& event) noexcept -> ApplicationResult {
        state.calls.emplace_back("callback");
        return event.identity == 81;
    };
    const auto first = channel.drain(callback, 2);
    check(first && *first == 2 && state.next == 2, "frontend budget leaves further native events unread");
    check(state.calls == std::vector<std::string>{"flush", "receive", "callback", "ack", "receive", "callback", "ack"},
          "native receive, application callback, and acknowledgement retain their required order");
    check(state.acknowledgements == std::vector<std::pair<int, bool>>{{81, true}, {82, false}},
          "frontend passes exact event identities and handled results");
    const auto rest = channel.drain(callback);
    check(rest && *rest == 1 && state.next == 3, "next drain continues with unconsumed event");
    const auto idle = channel.drain(callback);
    check(idle && *idle == 0, "would-block is successful zero work");

    State many;
    for (int i = 0; i < 257; ++i) many.events.push_back({i});
    const Channel burst{Native{many}};
    const auto bounded = burst.drain([](const Record&) noexcept -> ApplicationResult { return false; });
    check(bounded && *bounded == 256 && many.next == 256, "default dispatch policy bounds one drain to 256 callbacks");
}

void exact_errors_and_precedence() noexcept {
    State state;
    state.events = {{27}};
    const Channel channel{Native{state}};
    const auto result = channel.drain([&](const Record&) noexcept -> ApplicationResult {
        state.calls.emplace_back("callback");
        return std::unexpected(ApplicationError{991});
    });
    static_assert(std::same_as<typename decltype(result)::error_type, std::variant<Failure, ApplicationError>>);
    check(!result && result.error().index() == 1 && std::get<1>(result.error()).identity == 991,
          "application error retains exact type and payload");
    check(state.acknowledgements == std::vector<std::pair<int, bool>>{{27, false}} &&
              state.calls == std::vector<std::string>{"flush", "receive", "callback", "ack"},
          "callback failure is acknowledged unhandled before it is returned");

    State native_failure;
    native_failure.receive_error = Failure{Code::native_failure(), 1234, "provider-specific detail"};
    const Channel failed{Native{native_failure}};
    int calls = 0;
    const auto receive = failed.drain([&](const Record&) noexcept -> ApplicationResult { ++calls; return true; });
    check(!receive && receive.error().index() == 0 && std::get<0>(receive.error()).native_status == 1234 &&
              std::get<0>(receive.error()).detail == "provider-specific detail" && calls == 0,
          "native error passes through without classification or callback");

    State both;
    both.events = {{31}};
    both.acknowledgement_error = Failure{Code::native_failure(), 88, "ack failed"};
    const Channel double_failure{Native{both}};
    const auto precedence = double_failure.drain([](const Record&) noexcept -> ApplicationResult {
        return std::unexpected(ApplicationError{77});
    });
    check(!precedence && precedence.error().index() == 0 && std::get<0>(precedence.error()).native_status == 88,
          "native acknowledgement failure takes precedence over callback failure");
    check(both.acknowledgements.size() == 1 && !both.acknowledgements.front().second,
          "failing callback still asks native ACK to report unhandled");

    State duplicate;
    duplicate.events = {{55}};
    const Channel same_error{Native{duplicate}};
    const auto same = same_error.drain([](const Record&) noexcept -> std::expected<bool, Failure> {
        return std::unexpected(Failure{Code::native_failure(), 56, "same type, application origin"});
    });
    static_assert(std::same_as<typename decltype(same)::error_type, std::variant<Failure, Failure>>);
    check(!same && same.error().index() == 1 && std::get<1>(same.error()).native_status == 56,
          "duplicate error types use explicit variant index and preserve application origin");
}

void pending_acknowledgement() noexcept {
    State state;
    state.events = {{41}, {42}};
    state.block_after_ack = true;
    const Channel channel{Native{state}};
    int callbacks = 0;
    const auto callback = [&](const Record&) noexcept -> ApplicationResult { ++callbacks; return true; };
    const auto first = channel.drain(callback);
    check(first && *first == 1 && callbacks == 1 && state.pending && state.next == 1,
          "pending ACK stops dispatch before a second event");
    state.blocked = true;
    const auto blocked = channel.drain(callback);
    check(blocked && *blocked == 0 && callbacks == 1 && state.next == 1,
          "blocked initial flush performs no receive or repeated callback");
    state.blocked = false;
    state.block_after_ack = false;
    const auto resumed = channel.drain(callback);
    check(resumed && *resumed == 1 && callbacks == 2 && !state.pending,
          "successful flush resumes dispatch without repeating prior callback");
    state.flush_error = Failure{Code::native_failure(), 71, "flush failed"};
    const auto failed = channel.drain(callback);
    check(!failed && failed.error().index() == 0 && std::get<0>(failed.error()).native_status == 71 && callbacks == 2,
          "initial flush failure stops before application dispatch");
}

} // namespace

int main() noexcept {
    validation_and_identity();
    order_and_budget();
    exact_errors_and_precedence();
    pending_acknowledgement();
    std::printf("sdk_input_channel_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
