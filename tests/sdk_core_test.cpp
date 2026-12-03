#include <sdk/app/activity_session.hpp>
#include <sdk/graphics/canvas.hpp>

#include <array>
#include <cstddef>
#include <functional>
#include <iostream>
#include <limits>
#include <optional>
#include <cstdlib>
#include <utility>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

namespace app = sdk::app;
namespace content = sdk::content;
namespace graphics = sdk::graphics;
namespace os = sdk::os;
namespace view = sdk::view;
using core::Error;
using core::ErrorCode;
using core::Result;
using core::Status;

template<class T>
concept IntegerCastable = requires(T value) { static_cast<int>(value); };

static_assert(!std::is_default_constructible_v<app::ActivityState>);
static_assert(!std::is_constructible_v<app::ActivityState, int>);
static_assert(!IntegerCastable<app::ActivityState>);
static_assert(std::is_trivially_copyable_v<app::ActivityState>);
static_assert(std::is_nothrow_copy_constructible_v<app::ActivityState>);
static_assert(noexcept(app::ActivityState::created() == app::ActivityState::destroyed()));
constexpr auto states = std::array{
    app::ActivityState::constructed(), app::ActivityState::created(),
    app::ActivityState::started(), app::ActivityState::resumed(),
    app::ActivityState::paused(), app::ActivityState::stopped(),
    app::ActivityState::destroyed(),
};
static_assert([]() noexcept {
    for (std::size_t left = 0; left < states.size(); ++left) {
        for (std::size_t right = left + 1; right < states.size(); ++right) {
            if (states[left] == states[right]) return false;
        }
    }
    return true;
}());
static_assert(std::is_nothrow_invocable_r_v<Status, decltype(&app::Activity::on_create),
                                         app::Activity&, content::Context&>);
static_assert(std::is_nothrow_invocable_r_v<Status, decltype(&app::Activity::on_start), app::Activity&>);
static_assert(std::is_nothrow_invocable_r_v<Status, decltype(&app::Activity::on_resume), app::Activity&>);
static_assert(std::is_nothrow_invocable_r_v<Status, decltype(&app::Activity::on_pause), app::Activity&>);
static_assert(std::is_nothrow_invocable_r_v<Status, decltype(&app::Activity::on_stop), app::Activity&>);
static_assert(std::is_nothrow_invocable_r_v<Status, decltype(&app::Activity::on_destroy), app::Activity&>);
static_assert(std::is_nothrow_invocable_r_v<Status, decltype(&app::Activity::on_draw),
                                         app::Activity&, graphics::Canvas&>);
static_assert(std::is_nothrow_invocable_r_v<Result<bool>, decltype(&app::Activity::on_input),
                                         app::Activity&, const view::InputEvent&>);
static_assert(std::is_nothrow_invocable_r_v<Result<bool>, decltype(&app::Activity::on_back), app::Activity&>);
static_assert(noexcept(std::declval<app::ActivitySession&>().create()));
static_assert(noexcept(std::declval<app::ActivitySession&>().start()));
static_assert(noexcept(std::declval<app::ActivitySession&>().resume()));
static_assert(noexcept(std::declval<app::ActivitySession&>().pause()));
static_assert(noexcept(std::declval<app::ActivitySession&>().stop()));
static_assert(noexcept(std::declval<app::ActivitySession&>().destroy()));
static_assert(noexcept(std::declval<app::ActivitySession&>().draw(std::declval<graphics::Canvas&>())));
static_assert(noexcept(std::declval<app::ActivitySession&>().input(std::declval<const view::InputEvent&>())));
static_assert(noexcept(std::declval<app::ActivitySession&>().back()));

int checks = 0;
int failures = 0;

void check(bool condition, std::string_view description) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

class TestWindow final : public view::Window {
public:
    [[nodiscard]] graphics::Extent extent() const noexcept override { return {3, 2}; }
    [[nodiscard]] Status redraw() noexcept override {
        if (std::exchange(fail_redraw, false)) {
            return std::unexpected(Error{ErrorCode::platform_error, "redraw refused", 91});
        }
        return {};
    }
    bool fail_redraw = false;
};

class TestContext final : public content::Context {
public:
    [[nodiscard]] view::Window& window() noexcept override { return window_; }
    [[nodiscard]] Status finish() noexcept override {
        if (std::exchange(fail_finish, false)) {
            return std::unexpected(Error{ErrorCode::permission_denied, "finish denied", 92});
        }
        return {};
    }
    void fail_next_redraw() noexcept { window_.fail_redraw = true; }
    bool fail_finish = false;
    [[nodiscard]] std::string_view package_name() const noexcept override { return "test.sdk"; }
    [[nodiscard]] const os::Capabilities& capabilities() const noexcept override { return capabilities_; }

private:
    TestWindow window_;
    os::Capabilities capabilities_{os::Capability::activity_lifecycle};
};

class RecordingActivity final : public app::Activity {
public:
    std::vector<std::string> calls;
    std::optional<std::string> fail_next;
    std::function<void()> on_start_hook;
    std::function<void()> on_draw_hook;
    content::Context* received_context = nullptr;
    bool redraw_on_input = false;
    bool finish_on_back = false;

    [[nodiscard]] Status on_create(content::Context& context) noexcept override {
        received_context = &context;
        return record("create");
    }
    [[nodiscard]] Status on_start() noexcept override {
        if (on_start_hook) { on_start_hook(); }
        return record("start");
    }
    [[nodiscard]] Status on_resume() noexcept override { return record("resume"); }
    [[nodiscard]] Status on_pause() noexcept override { return record("pause"); }
    [[nodiscard]] Status on_stop() noexcept override { return record("stop"); }
    [[nodiscard]] Status on_destroy() noexcept override { return record("destroy"); }
    [[nodiscard]] Status on_draw(graphics::Canvas&) noexcept override {
        if (on_draw_hook) { on_draw_hook(); }
        return record("draw");
    }
    [[nodiscard]] Result<bool> on_input(const view::InputEvent&) noexcept override {
        calls.emplace_back("input");
        if (redraw_on_input) {
            if (auto result = received_context->window().redraw(); !result) {
                return std::unexpected(result.error());
            }
        }
        return true;
    }
    [[nodiscard]] Result<bool> on_back() noexcept override {
        calls.emplace_back("back");
        if (finish_on_back) {
            if (auto result = received_context->finish(); !result) {
                return std::unexpected(result.error());
            }
        }
        return true;
    }

private:
    [[nodiscard]] Status record(std::string_view name) noexcept {
        calls.emplace_back(name);
        if (fail_next == name) {
            fail_next.reset();
            return std::unexpected(Error{ErrorCode::platform_error, std::string(name), 73});
        }
        return {};
    }
};

void canvas_tests() noexcept {
    std::array<std::byte, 28> storage;
    storage.fill(std::byte{0xee});
    auto canvas = graphics::Canvas::from_rgba8888(storage, {3, 2}, 16);
    check(canvas.has_value(), "last row needs visible pixels, not trailing padding");
    if (!canvas) { return; }
    check(canvas->extent() == graphics::Extent{3, 2} && canvas->stride_bytes() == 16,
          "canvas retains its pixel extent and byte stride");
    check(canvas->row(0).size() == 12 && canvas->row(1).data() == storage.data() + 16,
          "row views exclude padding and honor stride");
    check(canvas->row(-1).empty() && canvas->row(2).empty(), "invalid rows are empty");
    canvas->clear({1, 2, 3, 4});
    check(storage[0] == std::byte{1} && storage[1] == std::byte{2} &&
              storage[2] == std::byte{3} && storage[3] == std::byte{4},
          "canvas writes RGBA byte order without alignment assumptions");
    check(storage[12] == std::byte{0xee} && storage[15] == std::byte{0xee},
          "drawing does not overwrite row padding");
    canvas->fill_rect({-2, -1, 4, 3}, {10, 20, 30});
    check(storage[0] == std::byte{10} && storage[4] == std::byte{10} &&
              storage[16] == std::byte{10} && storage[20] == std::byte{10} &&
              storage[8] == std::byte{1} && storage[24] == std::byte{1},
          "negative rectangles clip to visible pixels in both dimensions");
    check(storage[3] == std::byte{255}, "color defaults to opaque alpha");
    const auto before = storage;
    constexpr auto maximum = std::numeric_limits<std::int32_t>::max();
    canvas->fill_rect({maximum - 1, maximum - 1, maximum, maximum}, {99, 99, 99});
    canvas->fill_rect({0, 0, -1, 2}, {99, 99, 99});
    check(storage == before, "overflowing bounds and negative sizes cannot escape the canvas");
    check(!graphics::Canvas::from_rgba8888(storage, {3, 2}, 11), "undersized stride is rejected");
    check(!graphics::Canvas::from_rgba8888(std::span(storage).first(27), {3, 2}, 16),
          "one-byte-short storage is rejected");
    check(!graphics::Canvas::from_rgba8888(storage, {0, 2}, 16) &&
              !graphics::Canvas::from_rgba8888(storage, {3, -1}, 16),
          "nonpositive canvas dimensions are rejected");
    check(!graphics::Canvas::from_rgba8888(storage, {1, 3},
                                          std::numeric_limits<std::size_t>::max()),
          "stride multiplication overflow is rejected");
}

void lifecycle_tests() noexcept {
    static_assert(!std::is_copy_constructible_v<app::ActivitySession>);
    static_assert(!std::is_move_constructible_v<app::ActivitySession>);
    RecordingActivity activity;
    TestContext context;
    app::ActivitySession session(activity, context);
    std::array<std::byte, 4> pixels{};
    auto prepared_canvas = graphics::Canvas::from_rgba8888(pixels, {1, 1}, 4);
    if (!prepared_canvas) std::exit(2);
    auto canvas = *prepared_canvas;
    const view::InputEvent input = view::FocusEvent{true};

    check(!session.resume() && !session.stop() && !session.draw(canvas) && !session.destroy(),
          "a new session cannot dispatch work before creation");
    check(activity.calls.empty(), "invalid transitions do not call the application");
    check(session.create().has_value() && activity.received_context == &context,
          "creation delivers the session's borrowed context");
    check(!session.create(), "creation cannot be repeated");
    check(session.draw(canvas).has_value(), "a created visible activity can draw before resume");
    check(session.resume().has_value(), "first resume starts and resumes the activity");
    check(session.resume().has_value(), "duplicate resume is idempotent");
    check(session.input(input).value_or(false) && session.back().value_or(false),
          "input and Back return the application's handling result");
    check(session.pause().has_value() && session.pause().has_value(), "pause is idempotent");
    check(!session.input(input) && !session.back(), "paused activities do not receive active input");
    check(session.resume().has_value(), "resume from pause does not start again");
    check(session.stop().has_value() && session.stop().has_value(), "stop sequences pause and stop once");
    check(!session.draw(canvas), "stopped activities cannot draw");
    check(session.resume().has_value(), "resume from stop starts again");
    check(session.destroy().has_value() && session.destroy().has_value(),
          "destroy sequences remaining callbacks and is idempotent");
    check(!session.input(input) && !session.resume() && !session.draw(canvas),
          "destroyed activities cannot receive later work");
    const std::vector<std::string> expected{
        "create", "draw", "start", "resume", "input", "back", "pause", "resume",
        "pause", "stop", "start", "resume", "pause", "stop", "destroy"};
    check(activity.calls == expected, "complete lifecycle preserves callback order and cardinality");
}

void failure_tests() noexcept {
    RecordingActivity activity;
    TestContext context;
    app::ActivitySession session(activity, context);
    activity.fail_next = "create";
    const auto failed_create = session.create();
    check(!failed_create && failed_create.error().native_code == 73 &&
              session.state() == app::ActivityState::constructed(),
          "failed creation preserves native error and incomplete state");
    check(session.create().has_value(), "failed creation can be retried without a stuck callback guard");
    activity.fail_next = "start";
    check(!session.resume() && session.state() == app::ActivityState::created(),
          "start failure prevents resume");
    activity.fail_next = "resume";
    check(!session.resume() && session.state() == app::ActivityState::started(),
          "resume failure retains the successfully completed start");
    check(session.resume().has_value(), "resume can be retried from started state");
    activity.fail_next = "pause";
    check(!session.destroy() && session.state() == app::ActivityState::resumed(),
          "destroy stops at a failed pause");
    activity.fail_next = "stop";
    check(!session.destroy() && session.state() == app::ActivityState::paused(),
          "destroy retains a completed pause when stop fails");
    activity.fail_next = "destroy";
    check(!session.destroy() && session.state() == app::ActivityState::stopped(),
          "destroy failure retains a completed stop");
    check(session.destroy().has_value() && session.state() == app::ActivityState::destroyed(),
          "destruction can retry only the outstanding transition");
}

void reentry_tests() noexcept {
    RecordingActivity activity;
    TestContext context;
    app::ActivitySession session(activity, context);
    check(session.create().has_value(), "create re-entry test activity");
    activity.on_start_hook = [&]() noexcept {
        check(!session.resume() && !session.destroy(), "callbacks reject recursive lifecycle dispatch");
    };
    check(session.resume().has_value(), "outer transition completes after rejected re-entry");
    std::array<std::byte, 4> pixels{};
    auto prepared_canvas = graphics::Canvas::from_rgba8888(pixels, {1, 1}, 4);
    if (!prepared_canvas) std::exit(2);
    auto canvas = *prepared_canvas;
    activity.on_draw_hook = [&]() noexcept {
        check(!session.back() && !session.input(view::FocusEvent{true}),
              "draw callback rejects recursive Back and input dispatch");
    };
    activity.fail_next = "draw";
    const auto failed_draw = session.draw(canvas);
    check(!failed_draw && failed_draw.error().native_code == 73 &&
              session.state() == app::ActivityState::resumed(),
          "recoverable draw failure preserves application error and lifecycle state");
    activity.on_draw_hook = {};
    check(session.draw(canvas).has_value(),
          "recoverable callback failure releases the dispatch guard for retry");

    os::Capabilities capabilities{os::Capability::software_window};
    check(capabilities.supports(os::Capability::software_window) &&
              !capabilities.supports(os::Capability::vulkan) &&
              !capabilities.supports(static_cast<os::Capability>(999)),
          "capabilities advertise only explicitly implemented features");
}

void service_failure_tests() noexcept {
    RecordingActivity activity;
    TestContext context;
    app::ActivitySession session(activity, context);
    check(session.create().has_value() && session.resume().has_value(),
          "service propagation fixture enters resumed state");
    activity.redraw_on_input = true;
    context.fail_next_redraw();
    const auto redraw_failure = session.input(view::FocusEvent{true});
    check(!redraw_failure && redraw_failure.error().code == ErrorCode::platform_error &&
              redraw_failure.error().message == "redraw refused" &&
              redraw_failure.error().native_code == 91 &&
              session.state() == app::ActivityState::resumed(),
          "noexcept input callback preserves recoverable redraw failure");
    check(session.input(view::FocusEvent{true}).value_or(false),
          "input dispatch retries after a returned redraw failure");
    activity.finish_on_back = true;
    context.fail_finish = true;
    const auto finish_failure = session.back();
    check(!finish_failure && finish_failure.error().code == ErrorCode::permission_denied &&
              finish_failure.error().message == "finish denied" &&
              finish_failure.error().native_code == 92 &&
              session.state() == app::ActivityState::resumed(),
          "noexcept Back callback preserves recoverable finish failure");
    check(session.back().value_or(false), "Back dispatch retries after a returned finish failure");
}

} // namespace

int main() noexcept {
    canvas_tests();
    lifecycle_tests();
    failure_tests();
    reentry_tests();
    service_failure_tests();
    std::cout << "SDK core: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
