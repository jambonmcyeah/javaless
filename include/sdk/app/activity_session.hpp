#pragma once

#include <sdk/app/activity.hpp>

namespace sdk::app {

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
    [[nodiscard]] core::Status create();
    [[nodiscard]] core::Status start();
    [[nodiscard]] core::Status resume();
    [[nodiscard]] core::Status pause();
    [[nodiscard]] core::Status stop();
    [[nodiscard]] core::Status destroy();
    [[nodiscard]] core::Status draw(graphics::RgbaFrame frame) noexcept;
    [[nodiscard]] core::Result<bool> input(const view::InputEvent& event) noexcept;
    [[nodiscard]] core::Result<bool> back() noexcept;

private:
    [[nodiscard]] core::Status start_impl();
    [[nodiscard]] core::Status pause_impl();
    [[nodiscard]] core::Status stop_impl();

    Activity& activity_;
    content::Context& context_;
    ActivityState state_ = ActivityState::constructed;
    bool active_ = false;
};

} // namespace sdk::app
