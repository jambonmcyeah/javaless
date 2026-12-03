#pragma once

#include <sdk/app/activity.hpp>

#include <cstdint>

namespace sdk::app {

// Completed session states. Factories name valid states without exposing an
// ordinal representation or allowing a default/unvalidated integer value.
class [[clang::trivial_abi]] ActivityState final {
public:
    [[nodiscard]] static constexpr ActivityState constructed() noexcept { return ActivityState(Value::constructed); }
    [[nodiscard]] static constexpr ActivityState created() noexcept { return ActivityState(Value::created); }
    [[nodiscard]] static constexpr ActivityState started() noexcept { return ActivityState(Value::started); }
    [[nodiscard]] static constexpr ActivityState resumed() noexcept { return ActivityState(Value::resumed); }
    [[nodiscard]] static constexpr ActivityState paused() noexcept { return ActivityState(Value::paused); }
    [[nodiscard]] static constexpr ActivityState stopped() noexcept { return ActivityState(Value::stopped); }
    [[nodiscard]] static constexpr ActivityState destroyed() noexcept { return ActivityState(Value::destroyed); }
    friend constexpr bool operator==(ActivityState, ActivityState) noexcept = default;

private:
    enum class Value : std::uint8_t { constructed, created, started, resumed, paused, stopped, destroyed };
    explicit constexpr ActivityState(Value value) noexcept : value_(value) {}
    Value value_;
};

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

    [[nodiscard, clang::always_inline]] ActivityState state() const noexcept { return state_; }
    [[nodiscard]] core::Status create() noexcept;
    [[nodiscard]] core::Status start() noexcept;
    [[nodiscard]] core::Status resume() noexcept;
    [[nodiscard]] core::Status pause() noexcept;
    [[nodiscard]] core::Status stop() noexcept;
    [[nodiscard]] core::Status destroy() noexcept;
    [[nodiscard]] core::Status draw(graphics::Canvas& canvas) noexcept;
    [[nodiscard]] core::Result<bool> input(const view::InputEvent& event) noexcept;
    [[nodiscard]] core::Result<bool> back() noexcept;

private:
    [[nodiscard]] core::Status start_impl() noexcept;
    [[nodiscard]] core::Status pause_impl() noexcept;
    [[nodiscard]] core::Status stop_impl() noexcept;

    Activity& activity_;
    content::Context& context_;
    ActivityState state_ = ActivityState::constructed();
    bool active_ = false;
};

} // namespace sdk::app
