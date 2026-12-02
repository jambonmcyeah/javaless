#pragma once

#include <javaless/app/activity.hpp>

namespace javaless::app {

enum class ActivityState { constructed, created, started, resumed, paused, stopped, destroyed };

// Platform-independent lifecycle sequencing. Activity and Context must outlive
// the session. Callers serialize access; callback re-entry is rejected.
class ActivitySession {
public:
    ActivitySession(ref<Activity> activity, ref<content::Context> context) noexcept
        : activity_(activity), context_(context) {}
    ActivitySession(const ActivitySession&) = delete;
    ActivitySession& operator=(const ActivitySession&) = delete;
    ActivitySession(ActivitySession&&) = delete;
    ActivitySession& operator=(ActivitySession&&) = delete;

    [[nodiscard]] ActivityState state() const noexcept { return state_; }
    [[nodiscard]] Status create() noexcept;
    [[nodiscard]] Status start() noexcept;
    [[nodiscard]] Status resume() noexcept;
    [[nodiscard]] Status pause() noexcept;
    [[nodiscard]] Status stop() noexcept;
    [[nodiscard]] Status destroy() noexcept;
    [[nodiscard]] Status draw(ref<graphics::Canvas> canvas) noexcept;
    [[nodiscard]] Result<bool> input(ref<const view::InputEvent> event) noexcept;
    [[nodiscard]] Result<bool> back() noexcept;

private:
    [[nodiscard]] Status start_impl() noexcept;
    [[nodiscard]] Status pause_impl() noexcept;
    [[nodiscard]] Status stop_impl() noexcept;

    ref<Activity> activity_;
    ref<content::Context> context_;
    ActivityState state_ = ActivityState::constructed;
    bool active_ = false;
};

} // namespace javaless::app
