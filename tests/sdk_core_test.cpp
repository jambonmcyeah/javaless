#include <sdk/app/activity_session.hpp>
#include <sdk/graphics/rgba_frame.hpp>

#include <array>
#include <cstddef>
#include <functional>
#include <iostream>
#include <limits>
#include <optional>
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
    [[nodiscard]] core::semantic::Extent extent() const noexcept override { return {3, 2}; }
    [[nodiscard]] Status redraw() override { return {}; }
};

class TestContext final : public content::Context {
public:
    [[nodiscard]] view::Window& window() override { return window_; }
    [[nodiscard]] Status finish() override { return {}; }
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

    [[nodiscard]] Status on_create(content::Context& context) override {
        received_context = &context;
        return record("create");
    }
    [[nodiscard]] Status on_start() override {
        if (on_start_hook) { on_start_hook(); }
        return record("start");
    }
    [[nodiscard]] Status on_resume() override { return record("resume"); }
    [[nodiscard]] Status on_pause() override { return record("pause"); }
    [[nodiscard]] Status on_stop() override { return record("stop"); }
    [[nodiscard]] Status on_destroy() override { return record("destroy"); }
    [[nodiscard]] Status on_draw(graphics::RgbaFrame) noexcept override {
        if (on_draw_hook) { on_draw_hook(); }
        return record("draw");
    }
    [[nodiscard]] Result<bool> on_input(const view::InputEvent&) noexcept override {
        calls.emplace_back("input");
        return true;
    }
    [[nodiscard]] Result<bool> on_back() noexcept override {
        calls.emplace_back("back");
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

void frame_tests() noexcept {
    std::array<std::byte, 28> storage{};
    const graphics::RgbaFrame frame{storage, {3, 2}, 16};
    check(frame.valid(), "visible bytes of the last row are sufficient");
    check(frame.extent == core::semantic::Extent{3, 2} && frame.stride_bytes == 16 &&
              frame.pixels.data() == storage.data(), "frame preserves borrowed identity and layout");
    check(!graphics::RgbaFrame{storage, {3, 2}, 11}.valid(), "undersized stride is rejected");
    check(!graphics::RgbaFrame{std::span(storage).first(27), {3, 2}, 16}.valid(), "one-byte-short storage is rejected");
    check(!graphics::RgbaFrame{storage, {0, 2}, 16}.valid() &&
              !graphics::RgbaFrame{storage, {3, -1}, 16}.valid(), "nonpositive dimensions are rejected");
    check(!graphics::RgbaFrame{storage, {1, 3}, std::numeric_limits<std::size_t>::max()}.valid(),
          "stride multiplication overflow is rejected before arithmetic");
}

void lifecycle_tests() {
    static_assert(!std::is_copy_constructible_v<app::ActivitySession>);
    static_assert(!std::is_move_constructible_v<app::ActivitySession>);
    RecordingActivity activity;
    TestContext context;
    app::ActivitySession session(activity, context);
    std::array<std::byte, 4> pixels{};
    const graphics::RgbaFrame frame{pixels, {1, 1}, 4};
    const view::InputEvent input = view::FocusEvent{true};

    check(!session.resume() && !session.stop() && !session.draw(frame) && !session.destroy(),
          "a new session cannot dispatch work before creation");
    check(activity.calls.empty(), "invalid transitions do not call the application");
    check(session.create().has_value() && activity.received_context == &context,
          "creation delivers the session's borrowed context");
    check(!session.create(), "creation cannot be repeated");
    check(session.draw(frame).has_value(), "a created visible activity can draw before resume");
    check(session.resume().has_value(), "first resume starts and resumes the activity");
    check(session.resume().has_value(), "duplicate resume is idempotent");
    check(session.input(input).value_or(false) && session.back().value_or(false),
          "input and Back return the application's handling result");
    check(session.pause().has_value() && session.pause().has_value(), "pause is idempotent");
    check(!session.input(input) && !session.back(), "paused activities do not receive active input");
    check(session.resume().has_value(), "resume from pause does not start again");
    check(session.stop().has_value() && session.stop().has_value(), "stop sequences pause and stop once");
    check(!session.draw(frame), "stopped activities cannot draw");
    check(session.resume().has_value(), "resume from stop starts again");
    check(session.destroy().has_value() && session.destroy().has_value(),
          "destroy sequences remaining callbacks and is idempotent");
    check(!session.input(input) && !session.resume() && !session.draw(frame),
          "destroyed activities cannot receive later work");
    const std::vector<std::string> expected{
        "create", "draw", "start", "resume", "input", "back", "pause", "resume",
        "pause", "stop", "start", "resume", "pause", "stop", "destroy"};
    check(activity.calls == expected, "complete lifecycle preserves callback order and cardinality");
}

void failure_tests() {
    RecordingActivity activity;
    TestContext context;
    app::ActivitySession session(activity, context);
    activity.fail_next = "create";
    const auto failed_create = session.create();
    check(!failed_create && failed_create.error().native_code == 73 &&
              session.state() == app::ActivityState::constructed,
          "failed creation preserves native error and incomplete state");
    check(session.create().has_value(), "failed creation can be retried without a stuck callback guard");
    activity.fail_next = "start";
    check(!session.resume() && session.state() == app::ActivityState::created,
          "start failure prevents resume");
    activity.fail_next = "resume";
    check(!session.resume() && session.state() == app::ActivityState::started,
          "resume failure retains the successfully completed start");
    check(session.resume().has_value(), "resume can be retried from started state");
    activity.fail_next = "pause";
    check(!session.destroy() && session.state() == app::ActivityState::resumed,
          "destroy stops at a failed pause");
    activity.fail_next = "stop";
    check(!session.destroy() && session.state() == app::ActivityState::paused,
          "destroy retains a completed pause when stop fails");
    activity.fail_next = "destroy";
    check(!session.destroy() && session.state() == app::ActivityState::stopped,
          "destroy failure retains a completed stop");
    check(session.destroy().has_value() && session.state() == app::ActivityState::destroyed,
          "destruction can retry only the outstanding transition");
}

void reentry_tests() {
    RecordingActivity activity;
    TestContext context;
    app::ActivitySession session(activity, context);
    check(session.create().has_value(), "create re-entry test activity");
    activity.on_start_hook = [&] {
        check(!session.resume() && !session.destroy(), "callbacks reject recursive lifecycle dispatch");
    };
    check(session.resume().has_value(), "outer transition completes after rejected re-entry");
    std::array<std::byte, 4> pixels{};
    const graphics::RgbaFrame frame{pixels, {1, 1}, 4};
    activity.on_draw_hook = [&]() noexcept {
        check(!session.draw(frame) && !session.input(view::FocusEvent{true}),
              "draw callbacks reject recursive frame and input dispatch");
    };
    activity.fail_next = "draw";
    const auto failed_draw = session.draw(frame);
    check(!failed_draw && failed_draw.error().native_code == 73,
          "draw callback preserves its ordinary expected failure");
    activity.on_draw_hook = {};
    check(session.draw(frame).has_value(), "callback guard resets after returned draw failure");
    const auto calls = activity.calls.size();
    check(!session.draw({pixels, {2, 1}, 4}) && activity.calls.size() == calls,
          "invalid frame is rejected before application callback");

    os::Capabilities capabilities{os::Capability::software_window};
    check(capabilities.supports(os::Capability::software_window) &&
              !capabilities.supports(os::Capability::vulkan) &&
              !capabilities.supports(static_cast<os::Capability>(999)),
          "capabilities advertise only explicitly implemented features");
}

} // namespace

int main() {
    frame_tests();
    lifecycle_tests();
    failure_tests();
    reentry_tests();
    std::cout << "SDK core: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
