#include "runtime/sdk_lifecycle.h"

#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using execapp::LifecycleTarget;
using javaless::app::ActivityState;

int checks = 0;
int failures = 0;

void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", description);
    }
}

class Window final : public javaless::view::Window {
public:
    javaless::graphics::Extent extent() const noexcept override { return {1, 1}; }
    javaless::Status redraw() noexcept override { return {}; }
};

class Context final : public javaless::content::Context {
public:
    javaless::ref<javaless::view::Window> window() noexcept override { return window_; }
    javaless::Status finish() noexcept override { return {}; }
    std::string_view package_name() const noexcept override { return "test.lifecycle"; }
    javaless::ref<const javaless::os::Capabilities> capabilities() const noexcept override { return capabilities_; }

private:
    Window window_;
    javaless::os::Capabilities capabilities_;
};

class Activity final : public javaless::app::Activity {
public:
    std::vector<std::string_view> calls;
    std::optional<std::string_view> fail_next;
    std::function<void()> on_start_hook;

    javaless::Status on_create(javaless::ref<javaless::content::Context>) noexcept override { return record("create"); }
    javaless::Status on_start() noexcept override {
        if (on_start_hook) on_start_hook();
        return record("start");
    }
    javaless::Status on_resume() noexcept override { return record("resume"); }
    javaless::Status on_pause() noexcept override { return record("pause"); }
    javaless::Status on_stop() noexcept override { return record("stop"); }
    javaless::Status on_destroy() noexcept override { return record("destroy"); }

private:
    javaless::Status record(std::string_view callback) noexcept {
        calls.push_back(callback);
        if (fail_next == callback) {
            fail_next.reset();
            return std::unexpected(javaless::Error{
                javaless::ErrorCode::platform_error, std::string(callback), 73});
        }
        return {};
    }
};

struct Fixture {
    Context context;
    Activity activity;
    javaless::app::ActivitySession session{activity, context};

    explicit Fixture(ActivityState initial = ActivityState::created) noexcept {
        if (initial == ActivityState::constructed) return;
        check(session.create().has_value(), "fixture creation failed");
        if (initial == ActivityState::started) {
            check(session.start().has_value(), "fixture start failed");
        } else if (initial == ActivityState::resumed || initial == ActivityState::paused ||
                   initial == ActivityState::stopped) {
            check(session.resume().has_value(), "fixture resume failed");
            if (initial == ActivityState::paused) check(session.pause().has_value(), "fixture pause failed");
            if (initial == ActivityState::stopped) check(session.stop().has_value(), "fixture stop failed");
        } else if (initial == ActivityState::destroyed) {
            check(session.destroy().has_value(), "fixture destroy failed");
        }
        check(session.state() == initial, "fixture reached wrong initial state");
        activity.calls.clear();
    }
};

void source_derived_paths() noexcept {
    struct Case {
        ActivityState initial;
        LifecycleTarget target;
        ActivityState final;
        std::vector<std::string_view> expected;
    };
    // Independent expected traces from the pinned AOSP helper. In particular,
    // created->stop is NOT interchangeable with started->stop.
    const std::vector<Case> cases{
        {ActivityState::created, LifecycleTarget::started, ActivityState::started, {"start"}},
        {ActivityState::created, LifecycleTarget::resumed, ActivityState::resumed, {"start", "resume"}},
        {ActivityState::created, LifecycleTarget::paused, ActivityState::paused, {"start", "resume", "pause"}},
        {ActivityState::created, LifecycleTarget::stopped, ActivityState::stopped, {"start", "resume", "pause", "stop"}},
        {ActivityState::created, LifecycleTarget::destroyed, ActivityState::destroyed, {"start", "resume", "pause", "stop", "destroy"}},
        {ActivityState::started, LifecycleTarget::stopped, ActivityState::stopped, {"stop"}},
        {ActivityState::started, LifecycleTarget::destroyed, ActivityState::destroyed, {"resume", "pause", "stop", "destroy"}},
        {ActivityState::resumed, LifecycleTarget::paused, ActivityState::paused, {"pause"}},
        {ActivityState::resumed, LifecycleTarget::stopped, ActivityState::stopped, {"pause", "stop"}},
        {ActivityState::resumed, LifecycleTarget::destroyed, ActivityState::destroyed, {"pause", "stop", "destroy"}},
        {ActivityState::paused, LifecycleTarget::resumed, ActivityState::resumed, {"resume"}},
        {ActivityState::paused, LifecycleTarget::stopped, ActivityState::stopped, {"stop"}},
        {ActivityState::stopped, LifecycleTarget::destroyed, ActivityState::destroyed, {"destroy"}},
        {ActivityState::stopped, LifecycleTarget::resumed, ActivityState::resumed, {"start", "resume"}},
        {ActivityState::stopped, LifecycleTarget::paused, ActivityState::paused, {"start", "resume", "pause"}},
        {ActivityState::resumed, LifecycleTarget::started, ActivityState::started, {"pause", "stop", "start"}},
        {ActivityState::paused, LifecycleTarget::started, ActivityState::started, {"stop", "start"}},
        {ActivityState::stopped, LifecycleTarget::started, ActivityState::started, {"start"}},
        {ActivityState::resumed, LifecycleTarget::resumed, ActivityState::resumed, {}},
        {ActivityState::paused, LifecycleTarget::paused, ActivityState::paused, {}},
        {ActivityState::stopped, LifecycleTarget::stopped, ActivityState::stopped, {}},
        {ActivityState::destroyed, LifecycleTarget::destroyed, ActivityState::destroyed, {}},
    };
    for (const auto& test : cases) {
        Fixture fixture(test.initial);
        const auto result = execapp::apply_lifecycle_request(fixture.session, test.target);
        check(result.has_value(), "valid framework lifecycle request failed");
        check(fixture.session.state() == test.final, "framework request reached wrong final SDK state");
        check(fixture.activity.calls == test.expected, "callback order differs from AOSP lifecycle path");
    }
}

void failed_intermediate_callback_stops_the_transaction() noexcept {
    struct Case {
        std::string_view failing;
        ActivityState retained;
        std::vector<std::string_view> expected;
    };
    const std::vector<Case> cases{
        {"start", ActivityState::created, {"start"}},
        {"resume", ActivityState::started, {"start", "resume"}},
        {"pause", ActivityState::resumed, {"start", "resume", "pause"}},
        {"stop", ActivityState::paused, {"start", "resume", "pause", "stop"}},
    };
    for (const auto& test : cases) {
        Fixture fixture;
        fixture.activity.fail_next = test.failing;
        const auto result = execapp::apply_lifecycle_request(fixture.session, LifecycleTarget::stopped);
        check(!result && result.error().native_code == 73 && result.error().message == test.failing,
              "adapter lost the application's callback failure");
        check(fixture.session.state() == test.retained && fixture.activity.calls == test.expected,
              "adapter continued after a failed callback or discarded a completed state");
    }
}

void reject_unavailable_sessions_and_reentry() noexcept {
    Fixture uncreated(ActivityState::constructed);
    check(!execapp::apply_lifecycle_request(uncreated.session, LifecycleTarget::paused) &&
          uncreated.activity.calls.empty(), "adapter fabricated creation for an unlaunched activity");
    Fixture destroyed(ActivityState::destroyed);
    check(!execapp::apply_lifecycle_request(destroyed.session, LifecycleTarget::resumed) &&
          destroyed.activity.calls.empty(), "adapter silently reused a destroyed activity");
    Fixture fixture;
    check(!execapp::apply_lifecycle_request(fixture.session, static_cast<LifecycleTarget>(999)),
          "invalid lifecycle target was accepted");
    fixture.activity.on_start_hook = [&]() noexcept {
        check(!execapp::apply_lifecycle_request(fixture.session, LifecycleTarget::started),
              "adapter bypassed the session's callback re-entry guard");
    };
    check(execapp::apply_lifecycle_request(fixture.session, LifecycleTarget::paused).has_value(),
          "rejecting re-entry broke the outer valid transition");
}

} // namespace

int main() noexcept {
    source_derived_paths();
    failed_intermediate_callback_stops_the_transaction();
    reject_unavailable_sessions_and_reentry();
    std::printf("Android 17 SDK lifecycle adapter: %d checks, %d failures (22 source-derived paths)\n",
                checks, failures);
    return failures == 0 ? 0 : 1;
}
