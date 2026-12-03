#include <sdk/app/activity_session.hpp>

#include <string>
#include <utility>

namespace sdk::app {
namespace {

[[nodiscard]] std::unexpected<core::Error> invalid(std::string message) noexcept {
    return std::unexpected(core::Error{core::ErrorCode::invalid_state, std::move(message)});
}

class CallbackScope {
public:
    explicit CallbackScope(bool& active) noexcept : active_(active) { active_ = true; }
    ~CallbackScope() noexcept { active_ = false; }
    CallbackScope(const CallbackScope&) = delete;
    CallbackScope& operator=(const CallbackScope&) = delete;

private:
    bool& active_;
};

} // namespace

core::Status ActivitySession::create() {
    if (active_ || state_ != ActivityState::constructed) {
        return invalid("Activity creation requires a new session without an active callback");
    }
    const CallbackScope scope(active_);
    if (auto result = activity_.on_create(context_); !result) {
        return result;
    }
    state_ = ActivityState::created;
    return {};
}

core::Status ActivitySession::start_impl() {
    if (state_ == ActivityState::started) {
        return {};
    }
    if (state_ != ActivityState::created && state_ != ActivityState::stopped) {
        return invalid("Activity start requires a created or stopped activity");
    }
    if (auto result = activity_.on_start(); !result) {
        return result;
    }
    state_ = ActivityState::started;
    return {};
}

core::Status ActivitySession::start() {
    if (active_) {
        return invalid("Lifecycle callback re-entry is not allowed");
    }
    const CallbackScope scope(active_);
    return start_impl();
}

core::Status ActivitySession::resume() {
    if (active_) {
        return invalid("Lifecycle callback re-entry is not allowed");
    }
    const CallbackScope scope(active_);
    if (state_ == ActivityState::resumed) {
        return {};
    }
    if (state_ == ActivityState::created || state_ == ActivityState::stopped) {
        if (auto result = start_impl(); !result) {
            return result;
        }
    }
    if (state_ != ActivityState::started && state_ != ActivityState::paused) {
        return invalid("Activity resume requires a started or paused activity");
    }
    if (auto result = activity_.on_resume(); !result) {
        return result;
    }
    state_ = ActivityState::resumed;
    return {};
}

core::Status ActivitySession::pause_impl() {
    if (state_ == ActivityState::paused) {
        return {};
    }
    if (state_ != ActivityState::resumed) {
        return invalid("Activity pause requires a resumed activity");
    }
    if (auto result = activity_.on_pause(); !result) {
        return result;
    }
    state_ = ActivityState::paused;
    return {};
}

core::Status ActivitySession::pause() {
    if (active_) {
        return invalid("Lifecycle callback re-entry is not allowed");
    }
    const CallbackScope scope(active_);
    return pause_impl();
}

core::Status ActivitySession::stop_impl() {
    if (state_ == ActivityState::stopped) {
        return {};
    }
    if (state_ == ActivityState::resumed) {
        if (auto result = pause_impl(); !result) {
            return result;
        }
    }
    if (state_ != ActivityState::started && state_ != ActivityState::paused) {
        return invalid("Activity stop requires a started, resumed, or paused activity");
    }
    if (auto result = activity_.on_stop(); !result) {
        return result;
    }
    state_ = ActivityState::stopped;
    return {};
}

core::Status ActivitySession::stop() {
    if (active_) {
        return invalid("Lifecycle callback re-entry is not allowed");
    }
    const CallbackScope scope(active_);
    return stop_impl();
}

core::Status ActivitySession::destroy() {
    if (active_) {
        return invalid("Lifecycle callback re-entry is not allowed");
    }
    const CallbackScope scope(active_);
    if (state_ == ActivityState::destroyed) {
        return {};
    }
    if (state_ == ActivityState::constructed) {
        return invalid("Activity destruction requires successful creation");
    }
    if (state_ != ActivityState::created && state_ != ActivityState::stopped) {
        if (auto result = stop_impl(); !result) {
            return result;
        }
    }
    if (auto result = activity_.on_destroy(); !result) {
        return result;
    }
    state_ = ActivityState::destroyed;
    return {};
}

core::Status ActivitySession::draw(graphics::RgbaFrame frame) noexcept {
    if (active_ || state_ == ActivityState::constructed || state_ == ActivityState::stopped ||
        state_ == ActivityState::destroyed) {
        return invalid("Drawing requires a visible activity without an active callback");
    }
    if (!frame.valid()) {
        return std::unexpected(core::Error{core::ErrorCode::invalid_argument,
            "Frame dimensions, stride, or storage are invalid"});
    }
    const CallbackScope scope(active_);
    return activity_.on_draw(frame);
}

core::Result<bool> ActivitySession::input(const view::InputEvent& event) noexcept {
    if (active_ || state_ != ActivityState::resumed) {
        return invalid("Input requires a resumed activity without an active callback");
    }
    const CallbackScope scope(active_);
    return activity_.on_input(event);
}

core::Result<bool> ActivitySession::back() noexcept {
    if (active_ || state_ != ActivityState::resumed) {
        return invalid("Back requires a resumed activity without an active callback");
    }
    const CallbackScope scope(active_);
    return activity_.on_back();
}

} // namespace sdk::app
