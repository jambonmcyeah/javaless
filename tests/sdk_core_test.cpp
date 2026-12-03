#include <javaless/app/activity_session.hpp>
#include <javaless/integration/context_access.hpp>
#include <javaless/os/capabilities.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace {

using namespace jl;
using Context = content::Context<>;
using Window = view::Window<>;
using Session = app::ActivitySession<>;
using State = app::ActivityState;
using Frame = graphics::RgbaFrame<>;
using Error = Context::Error;

int checks = 0;
int failures = 0;

void check(bool condition, std::string_view description) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

template<class Value>
bool invalid(const std::expected<Value, Session::Error>& result,
             semantic::ErrorCode code = semantic::ErrorCode::invalid_state()) noexcept {
    if (result) return false;
    const auto* failure = std::get_if<app::LifecycleFailure>(&result.error());
    return failure && failure->code == code && !failure->message.empty();
}

template<class Value>
bool callback_failed(const std::expected<Value, Session::Error>& result,
                     std::string_view message) noexcept {
    if (result) return false;
    const auto* error = std::get_if<Error>(&result.error());
    return error && error->code == Error::Code::platform_error() &&
        error->message == message && error->native_code == 73;
}

class RecordingActivity final : public app::Activity<> {
public:
    std::array<std::string_view, 128> calls{};
    std::size_t count = 0;
    std::string_view fail_next;
    std::string_view hook_on;
    void (*hook)(RecordingActivity&) noexcept = nullptr;
    Session* session = nullptr;
    Context received_context;
    Frame frame_for_reentry{};
    std::byte* received_pixels = nullptr;
    std::size_t received_stride = 0;
    bool input_handled = true;
    bool back_handled = true;

    [[nodiscard]] Status on_create(Context context) noexcept override {
        received_context = context;
        return record("create");
    }
    [[nodiscard]] Status on_start() noexcept override { return record("start"); }
    [[nodiscard]] Status on_resume() noexcept override { return record("resume"); }
    [[nodiscard]] Status on_pause() noexcept override { return record("pause"); }
    [[nodiscard]] Status on_stop() noexcept override { return record("stop"); }
    [[nodiscard]] Status on_destroy() noexcept override { return record("destroy"); }
    [[nodiscard]] Status on_draw(Frame frame) noexcept override {
        received_pixels = frame.pixels.data();
        received_stride = frame.stride_bytes;
        return record("draw");
    }
    [[nodiscard]] Result<bool> on_input(const view::InputEvent&) noexcept override {
        if (auto result = record("input"); !result) return std::unexpected(std::move(result.error()));
        return input_handled;
    }
    [[nodiscard]] Result<bool> on_back() noexcept override {
        if (auto result = record("back"); !result) return std::unexpected(std::move(result.error()));
        return back_handled;
    }
    [[nodiscard]] std::span<const std::string_view> recorded() const noexcept {
        return std::span(calls).first(count);
    }

private:
    [[nodiscard]] Status record(std::string_view name) noexcept {
        if (count == calls.size()) std::terminate();
        calls[count++] = name;
        if (hook && hook_on == name) hook(*this);
        if (fail_next == name) {
            fail_next = {};
            return std::unexpected(Error{Error::Code::platform_error(), std::string(name), 73});
        }
        return {};
    }
};

static_assert(requires(std::unique_ptr<RecordingActivity> activity) {
    { app::run(0, nullptr, std::move(activity)) } noexcept -> std::same_as<int>;
});

void view_tests() noexcept {
    static_assert(Reference<Context> && Reference<Window>);
    static_assert(!std::is_polymorphic_v<Context> && !std::is_polymorphic_v<Window>);
    static_assert(sizeof(Context) == sizeof(context_fixture::Context));
    static_assert(sizeof(Window) == sizeof(context_fixture::Window));
    static_assert(std::same_as<graphics::Extent<>, context_fixture::Window::Extent>);
    static_assert(std::same_as<os::Capabilities<>, context_fixture::Context::Capabilities>);
    static_assert(std::same_as<os::Capability<>, context_fixture::Context::Capabilities::Capability>);
    static_assert(std::same_as<Context::Error, context_fixture::Context::Error>);
    static_assert(!std::is_constructible_v<Context, context_fixture::Context>);
    static_assert(!std::is_constructible_v<Window, context_fixture::Window>);
    static_assert(backend::ClosedCode<State>);
    static_assert(!std::is_constructible_v<State, int> && !std::is_default_constructible_v<State>);

    Context empty;
    check(empty.package_name().empty() && !empty.finish(), "empty context delegates explicit backend failure");
    check(empty.window().extent() == semantic::Extent{0, 0} && !empty.window().redraw(),
          "empty window delegates empty extent and explicit failure");
    empty.release();
    empty.window().release();

    context_fixture::State state;
    auto context = integration::ContextAccess::create<>(context_fixture::Context{&state});
    auto window = context.window();
    check(context.package_name() == "test.sdk", "context forwards borrowed package metadata");
    check(context.capabilities().supports(os::Capability<>::software_window()) &&
          !context.capabilities().supports(os::Capability<>::vulkan()), "capabilities retain backend values");
    check(window.extent() == semantic::Extent{3, 2}, "window returns the exported extent");
    auto copied_context = context;
    auto copied_window = window;
    check(state.context_releases == 0 && state.window_releases == 0,
          "copying frontend views neither retains nor cleans up");
    state.extent = {17, 29};
    check(copied_window.extent() == semantic::Extent{17, 29}, "copied window observes the same live backend state");
    check(copied_context.finish().has_value() && copied_window.redraw().has_value() &&
          state.finish_requests == 1 && state.redraw_requests == 1, "operations reach the selected backend directly");
    state.reject_finish = true;
    state.reject_redraw = true;
    const auto finish = context.finish();
    const auto redraw = window.redraw();
    check(!finish && finish.error().native_code == 63 && finish.error().message == "finish was rejected",
          "context preserves exported error diagnostic and native code");
    check(!redraw && redraw.error().native_code == 47 && redraw.error().message == "redraw was rejected",
          "window preserves exported error diagnostic and native code");
    copied_context.release();
    copied_window.release();
    copied_context.release();
    copied_window.release();
    check(state.context_releases == 1 && state.window_releases == 1,
          "release forwards once for each nonempty fixture view and empties that view");
    check(copied_context.package_name().empty() && context.package_name() == "test.sdk",
          "emptying one fixture view does not overwrite another copy");
    state.alive = false;
    check(context.package_name().empty() && !context.finish() && !window.redraw(),
          "backend invalidation is observed while its state storage remains alive");
}

void frame_tests() noexcept {
    std::array<std::byte, 28> pixels{};
    Frame frame{pixels, {3, 2}, 16};
    check(frame.valid(), "last row requires visible bytes without trailing padding");
    check(frame.pixels.data() == pixels.data() && frame.stride_bytes == 16,
          "frame is a borrowed descriptor and performs no copy or drawing");
    check(!Frame{std::span(pixels).first(27), {3, 2}, 16}.valid(), "one-byte-short frame is invalid");
    check(!Frame{pixels, {3, 2}, 11}.valid(), "stride smaller than visible row is invalid");
    check(!Frame{pixels, {0, 2}, 16}.valid() && !Frame{pixels, {3, -1}, 16}.valid(),
          "nonpositive frame dimensions are invalid");
    check(!Frame{pixels, {1, 3}, std::numeric_limits<std::size_t>::max()}.valid(),
          "frame size overflow is rejected without touching memory");
    check(Frame{std::span(pixels).first(4), {1, 1}, std::numeric_limits<std::size_t>::max()}.valid(),
          "single row does not require a subsequent stride or trailing padding");
    check(!Frame{pixels, {std::numeric_limits<std::int32_t>::max(), 1}, 4}.valid(),
          "huge width cannot validate against a small mapping");

    context_fixture::State state;
    RecordingActivity activity;
    Session session(activity, integration::ContextAccess::create<>(context_fixture::Context{&state}));
    check(session.create().has_value(), "create frame test activity");
    const auto count = activity.count;
    const auto malformed = session.draw(Frame{std::span(pixels).first(27), {3, 2}, 16});
    check(invalid(malformed, semantic::ErrorCode::invalid_argument()) && activity.count == count,
          "invalid frame produces a typed lifecycle failure before callback dispatch");
    check(session.draw(frame).has_value() && activity.received_pixels == pixels.data() &&
          activity.received_stride == 16, "draw receives the original mapping and byte stride");
}

void lifecycle_tests() noexcept {
    static_assert(!std::is_copy_constructible_v<Session> && !std::is_move_constructible_v<Session>);
    context_fixture::State state;
    auto context = integration::ContextAccess::create<>(context_fixture::Context{&state});
    RecordingActivity activity;
    app::ActivitySession session(activity, context);
    static_assert(std::same_as<decltype(session), Session>);
    std::array<std::byte, 4> pixels{};
    const Frame frame{pixels, {1, 1}, 4};
    const view::InputEvent input = view::FocusEvent{true};
    check(invalid(session.resume()) && invalid(session.stop()) && invalid(session.draw(frame)) &&
          invalid(session.destroy()), "a new session rejects work before creation");
    check(activity.count == 0, "invalid transitions never call application code");
    check(session.create().has_value() && activity.received_context.package_name() == "test.sdk",
          "creation delivers the selected context as a borrowed value");
    check(activity.received_context.window().redraw().has_value() && state.redraw_requests == 1,
          "created application context refers to the original backend state");
    check(invalid(session.create()), "creation cannot be repeated");
    check(session.draw(frame).has_value(), "a created visible activity can draw before resume");
    check(session.resume().has_value(), "first resume sequences start then resume");
    check(session.resume().has_value(), "duplicate resume is idempotent");
    check(session.input(input).value_or(false) && session.back().value_or(false),
          "input and Back preserve handled results");
    check(session.pause().has_value() && session.pause().has_value(), "pause is idempotent");
    check(invalid(session.input(input)) && invalid(session.back()), "paused activity rejects active input");
    check(session.resume().has_value(), "resume after pause does not start again");
    check(session.stop().has_value() && session.stop().has_value(), "stop sequences pause and stop once");
    check(invalid(session.draw(frame)), "stopped activity rejects drawing");
    check(session.resume().has_value(), "resume after stop starts again");
    check(session.destroy().has_value() && session.destroy().has_value(), "destroy is ordered and idempotent");
    check(invalid(session.input(input)) && invalid(session.resume()) && invalid(session.draw(frame)),
          "destroyed activity rejects subsequent work");
    constexpr std::array expected{"create", "draw", "start", "resume", "input", "back", "pause", "resume",
                                  "pause", "stop", "start", "resume", "pause", "stop", "destroy"};
    check(std::ranges::equal(activity.recorded(), expected), "lifecycle callback order and cardinality are preserved");

    RecordingActivity second;
    Session never_started(second, context);
    check(never_started.create().has_value() && never_started.destroy().has_value() && second.count == 2,
          "created activity can destroy without fictitious start or stop callbacks");
}

void failure_tests() noexcept {
    context_fixture::State state;
    RecordingActivity activity;
    Session session(activity, integration::ContextAccess::create<>(context_fixture::Context{&state}));
    activity.fail_next = "create";
    check(callback_failed(session.create(), "create") && session.state() == State::constructed(),
          "creation failure retains exported error and incomplete state");
    check(session.create().has_value(), "failed creation releases the callback guard for retry");
    activity.fail_next = "start";
    check(callback_failed(session.resume(), "start") && session.state() == State::created(),
          "start failure prevents resume");
    activity.fail_next = "resume";
    check(callback_failed(session.resume(), "resume") && session.state() == State::started(),
          "resume failure retains successful start");
    check(session.resume().has_value(), "resume retries from the last completed state");
    activity.fail_next = "pause";
    check(callback_failed(session.destroy(), "pause") && session.state() == State::resumed(),
          "destroy stops at a failed pause");
    activity.fail_next = "stop";
    check(callback_failed(session.destroy(), "stop") && session.state() == State::paused(),
          "destroy retains completed pause when stop fails");
    activity.fail_next = "destroy";
    check(callback_failed(session.destroy(), "destroy") && session.state() == State::stopped(),
          "destroy failure retains completed stop");
    check(session.destroy().has_value() && session.state() == State::destroyed(),
          "destroy retries only the outstanding callback");

    RecordingActivity events;
    Session event_session(events, integration::ContextAccess::create<>(context_fixture::Context{&state}));
    check(event_session.create().has_value() && event_session.resume().has_value(), "resume event failure test");
    const view::InputEvent input = view::FocusEvent{true};
    events.fail_next = "input";
    check(callback_failed(event_session.input(input), "input") && event_session.state() == State::resumed(),
          "input failure preserves non-void typed failure and lifecycle state");
    events.fail_next = "back";
    check(callback_failed(event_session.back(), "back"), "Back failure preserves its exported error");
    events.input_handled = false;
    events.back_handled = false;
    const auto input_result = event_session.input(input);
    const auto back_result = event_session.back();
    check(input_result && !*input_result && back_result && !*back_result,
          "unhandled input and Back remain successful false results");
}

void reentry_tests() noexcept {
    context_fixture::State state;
    RecordingActivity activity;
    Session session(activity, integration::ContextAccess::create<>(context_fixture::Context{&state}));
    activity.session = &session;
    std::array<std::byte, 4> pixels{};
    activity.frame_for_reentry = {pixels, {1, 1}, 4};
    activity.hook = [](RecordingActivity& app) noexcept {
        check(invalid(app.session->create()) && invalid(app.session->start()) &&
              invalid(app.session->resume()) && invalid(app.session->pause()) &&
              invalid(app.session->stop()) && invalid(app.session->destroy()),
              "application callback rejects every recursive lifecycle operation");
        const view::InputEvent event = view::FocusEvent{true};
        check(invalid(app.session->draw(app.frame_for_reentry)) && invalid(app.session->input(event)) &&
              invalid(app.session->back()), "application callback rejects recursive drawing and input");
    };
    activity.hook_on = "create";
    check(session.create().has_value(), "outer create survives rejected callback re-entry");
    activity.hook_on = "start";
    check(session.resume().has_value(), "outer resume survives rejected callback re-entry");
    activity.hook_on = "draw";
    activity.fail_next = "draw";
    check(callback_failed(session.draw(activity.frame_for_reentry), "draw"),
          "draw callback can report failure after rejected re-entry");
    activity.hook = nullptr;
    check(session.draw(activity.frame_for_reentry).has_value(), "failed noexcept callback clears the active guard");
    const auto lifecycle = session.create();
    check(!lifecycle && std::visit([](const auto& error) noexcept -> std::string_view {
        return error.message;
    }, lifecycle.error()).starts_with("Activity creation"), "session errors expose diagnostics through either variant");
}

// A non-aggregate, move-only exported error proves that the dispatcher neither
// fabricates a backend error for its own failures nor copies callback payloads.
class MoveOnlyError final {
public:
    using Code = semantic::ErrorCode;
    Code code;
    std::string message;
    int native_code;
    std::unique_ptr<int> detail;
    MoveOnlyError(MoveOnlyError&&) noexcept = default;
    MoveOnlyError& operator=(MoveOnlyError&&) noexcept = default;
    MoveOnlyError(const MoveOnlyError&) = delete;
    MoveOnlyError& operator=(const MoveOnlyError&) = delete;
    [[nodiscard]] static MoveOnlyError failure() noexcept { return MoveOnlyError{}; }
private:
    MoveOnlyError() noexcept : code(Code::platform_error()), message("typed payload"), native_code(91),
                              detail(std::make_unique<int>(127)) {}
};

struct AlternateExtent { std::int32_t width; std::int32_t height; std::int32_t scale; };
struct AlternateWindow {
    using Error = MoveOnlyError;
    using Extent = AlternateExtent;
    void release() noexcept {}
    [[nodiscard]] Extent extent() const noexcept { return {7, 8, 2}; }
    [[nodiscard]] std::expected<void, Error> redraw() const noexcept { return {}; }
};
struct AlternateContext {
    using Error = MoveOnlyError;
    using Window = AlternateWindow;
    using Capabilities = semantic::Capabilities;
    void release() noexcept {}
    [[nodiscard]] Window window() const noexcept { return {}; }
    [[nodiscard]] std::expected<void, Error> finish() const noexcept { return {}; }
    [[nodiscard]] std::string_view package_name() const noexcept { return "alternate"; }
    [[nodiscard]] Capabilities capabilities() const noexcept { return {}; }
};
struct AlternateProvider { using Context = AlternateContext; };
class AlternateActivity final : public app::Activity<AlternateProvider> {
public:
    [[nodiscard]] Status on_create(content::Context<AlternateProvider>) noexcept override {
        return std::unexpected(MoveOnlyError::failure());
    }
};

void associated_type_tests() noexcept {
    static_assert(backend::ContextProvider<AlternateProvider>);
    static_assert(!std::is_copy_constructible_v<MoveOnlyError> && !std::is_aggregate_v<MoveOnlyError>);
    static_assert(std::same_as<graphics::Extent<AlternateProvider>, AlternateExtent>);
    AlternateActivity activity;
    const auto context = integration::ContextAccess::create<AlternateProvider>(AlternateContext{});
    app::ActivitySession<AlternateProvider> session(activity, context);
    const auto failure = session.create();
    const auto* payload = failure ? nullptr : std::get_if<MoveOnlyError>(&failure.error());
    check(payload && payload->detail && *payload->detail == 127 && payload->native_code == 91,
          "session moves the exact backend error including a unique payload");
    check(session.state() == State::constructed(), "move-only callback failure leaves creation incomplete");
    const auto invalid_transition = session.resume();
    check(!invalid_transition && std::holds_alternative<app::LifecycleFailure>(invalid_transition.error()),
          "lifecycle failure needs no backend error constructor or copy operation");
    check(context.window().extent().scale == 2, "alternate provider retains its actual exported extent type");
}

} // namespace

int main() noexcept {
    view_tests();
    frame_tests();
    lifecycle_tests();
    failure_tests();
    reentry_tests();
    associated_type_tests();
    std::cout << "SDK core: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
