#pragma once

#include <javaless/app/activity.hpp>

namespace javaless::app {

enum class ActivityState { constructed, created, started, resumed, paused, stopped, destroyed };

// Platform-independent lifecycle sequencing. Activity and Context must outlive
// the session. Callers serialize access; callback re-entry is rejected.
class ActivitySession {
public:
    ActivitySession(Activity& activity, content::Context& context) noexcept
        : activity_(activity), context_(context) {}
    ActivitySession(const ActivitySession&) = delete;
    ActivitySession& operator=(const ActivitySession&) = delete;
    ActivitySession(ActivitySession&&) = delete;
    ActivitySession& operator=(ActivitySession&&) = delete;

    [[nodiscard]] ActivityState state() const noexcept { return state_; }
    [[nodiscard]] Status create();
    [[nodiscard]] Status start();
    [[nodiscard]] Status resume();
    [[nodiscard]] Status pause();
    [[nodiscard]] Status stop();
    [[nodiscard]] Status destroy();
    [[nodiscard]] Status draw(graphics::Canvas& canvas);
    [[nodiscard]] Result<bool> input(const view::InputEvent& event);
    [[nodiscard]] Result<bool> back();

private:
    [[nodiscard]] Status start_impl();
    [[nodiscard]] Status pause_impl();
    [[nodiscard]] Status stop_impl();

    Activity& activity_;
    content::Context& context_;
    ActivityState state_ = ActivityState::constructed;
    bool active_ = false;
};

} // namespace javaless::app
