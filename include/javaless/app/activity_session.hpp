#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/app/activity.hpp>

namespace jl::app {

template<backend::Backend T = DefaultBackend>
struct ActivityStates {
    enum class State { constructed, created, started, resumed, paused, stopped, destroyed };
};
template<backend::Backend T = DefaultBackend>
using ActivityState = typename ActivityStates<T>::State;

// Platform-independent lifecycle sequencing. Activity and Context must outlive
// the session. Callers serialize access; callback re-entry is rejected.
template<backend::Backend T = DefaultBackend>
    requires backend::Context<T>
class ActivitySession {
public:
    ActivitySession(ref<Activity<T>> activity, ref<content::Context<T>> context) noexcept
        : activity_(activity), context_(context) {}
    ActivitySession(const ActivitySession&) = delete;
    ActivitySession& operator=(const ActivitySession&) = delete;
    ActivitySession(ActivitySession&&) = delete;
    ActivitySession& operator=(ActivitySession&&) = delete;

    [[nodiscard]] ActivityState<T> state() const noexcept { return state_; }
    [[nodiscard]] Status<T> create() noexcept;
    [[nodiscard]] Status<T> start() noexcept;
    [[nodiscard]] Status<T> resume() noexcept;
    [[nodiscard]] Status<T> pause() noexcept;
    [[nodiscard]] Status<T> stop() noexcept;
    [[nodiscard]] Status<T> destroy() noexcept;
    [[nodiscard]] Status<T> draw(std::span<std::byte> pixels, graphics::Extent<T> extent,
                                 std::size_t stride_bytes) noexcept;
    [[nodiscard]] Result<bool, Error<T>> input(ref<const view::InputEvent<T>> event) noexcept;
    [[nodiscard]] Result<bool, Error<T>> back() noexcept;

private:
    [[nodiscard]] Status<T> start_impl() noexcept;
    [[nodiscard]] Status<T> pause_impl() noexcept;
    [[nodiscard]] Status<T> stop_impl() noexcept;

    ref<Activity<T>> activity_;
    ref<content::Context<T>> context_;
    ActivityState<T> state_ = ActivityState<T>::constructed;
    bool active_ = false;
};

namespace detail {

template<backend::Backend T>
[[nodiscard]] inline std::unexpected<Error<T>> invalid(std::string message) noexcept {
    return std::unexpected(Error<T>{ErrorCode<T>::invalid_state(), std::move(message)});
}

class CallbackScope {
public:
    explicit CallbackScope(ref<bool> active) noexcept : active_(active) { *active_ = true; }
    ~CallbackScope() noexcept { *active_ = false; }
    CallbackScope(const CallbackScope&) = delete;
    CallbackScope& operator=(const CallbackScope&) = delete;

private:
    ref<bool> active_;
};

} // namespace detail

template<backend::Backend T>
    requires backend::Context<T>
Status<T> ActivitySession<T>::create() noexcept {
    if (active_ || state_ != ActivityState<T>::constructed) {
        return detail::invalid<T>("Activity creation requires a new session without an active callback");
    }
    const detail::CallbackScope scope(active_);
    if (auto result = activity_->on_create(context_); !result) {
        return result;
    }
    state_ = ActivityState<T>::created;
    return {};
}

template<backend::Backend T>
    requires backend::Context<T>
Status<T> ActivitySession<T>::start_impl() noexcept {
    if (state_ == ActivityState<T>::started) {
        return {};
    }
    if (state_ != ActivityState<T>::created && state_ != ActivityState<T>::stopped) {
        return detail::invalid<T>("Activity start requires a created or stopped activity");
    }
    if (auto result = activity_->on_start(); !result) {
        return result;
    }
    state_ = ActivityState<T>::started;
    return {};
}

template<backend::Backend T>
    requires backend::Context<T>
Status<T> ActivitySession<T>::start() noexcept {
    if (active_) {
        return detail::invalid<T>("Lifecycle callback re-entry is not allowed");
    }
    const detail::CallbackScope scope(active_);
    return start_impl();
}

template<backend::Backend T>
    requires backend::Context<T>
Status<T> ActivitySession<T>::resume() noexcept {
    if (active_) {
        return detail::invalid<T>("Lifecycle callback re-entry is not allowed");
    }
    const detail::CallbackScope scope(active_);
    if (state_ == ActivityState<T>::resumed) {
        return {};
    }
    if (state_ == ActivityState<T>::created || state_ == ActivityState<T>::stopped) {
        if (auto result = start_impl(); !result) {
            return result;
        }
    }
    if (state_ != ActivityState<T>::started && state_ != ActivityState<T>::paused) {
        return detail::invalid<T>("Activity resume requires a started or paused activity");
    }
    if (auto result = activity_->on_resume(); !result) {
        return result;
    }
    state_ = ActivityState<T>::resumed;
    return {};
}

template<backend::Backend T>
    requires backend::Context<T>
Status<T> ActivitySession<T>::pause_impl() noexcept {
    if (state_ == ActivityState<T>::paused) {
        return {};
    }
    if (state_ != ActivityState<T>::resumed) {
        return detail::invalid<T>("Activity pause requires a resumed activity");
    }
    if (auto result = activity_->on_pause(); !result) {
        return result;
    }
    state_ = ActivityState<T>::paused;
    return {};
}

template<backend::Backend T>
    requires backend::Context<T>
Status<T> ActivitySession<T>::pause() noexcept {
    if (active_) {
        return detail::invalid<T>("Lifecycle callback re-entry is not allowed");
    }
    const detail::CallbackScope scope(active_);
    return pause_impl();
}

template<backend::Backend T>
    requires backend::Context<T>
Status<T> ActivitySession<T>::stop_impl() noexcept {
    if (state_ == ActivityState<T>::stopped) {
        return {};
    }
    if (state_ == ActivityState<T>::resumed) {
        if (auto result = pause_impl(); !result) {
            return result;
        }
    }
    if (state_ != ActivityState<T>::started && state_ != ActivityState<T>::paused) {
        return detail::invalid<T>("Activity stop requires a started, resumed, or paused activity");
    }
    if (auto result = activity_->on_stop(); !result) {
        return result;
    }
    state_ = ActivityState<T>::stopped;
    return {};
}

template<backend::Backend T>
    requires backend::Context<T>
Status<T> ActivitySession<T>::stop() noexcept {
    if (active_) {
        return detail::invalid<T>("Lifecycle callback re-entry is not allowed");
    }
    const detail::CallbackScope scope(active_);
    return stop_impl();
}

template<backend::Backend T>
    requires backend::Context<T>
Status<T> ActivitySession<T>::destroy() noexcept {
    if (active_) {
        return detail::invalid<T>("Lifecycle callback re-entry is not allowed");
    }
    const detail::CallbackScope scope(active_);
    if (state_ == ActivityState<T>::destroyed) {
        return {};
    }
    if (state_ == ActivityState<T>::constructed) {
        return detail::invalid<T>("Activity destruction requires successful creation");
    }
    if (state_ != ActivityState<T>::created && state_ != ActivityState<T>::stopped) {
        if (auto result = stop_impl(); !result) {
            return result;
        }
    }
    if (auto result = activity_->on_destroy(); !result) {
        return result;
    }
    state_ = ActivityState<T>::destroyed;
    return {};
}

template<backend::Backend T>
    requires backend::Context<T>
Status<T> ActivitySession<T>::draw(std::span<std::byte> pixels, graphics::Extent<T> extent,
                                     std::size_t stride_bytes) noexcept {
    if (active_ || state_ == ActivityState<T>::constructed || state_ == ActivityState<T>::stopped ||
        state_ == ActivityState<T>::destroyed) {
        return detail::invalid<T>("Drawing requires a visible activity without an active callback");
    }
    const detail::CallbackScope scope(active_);
    return activity_->on_draw(pixels, extent, stride_bytes);
}

template<backend::Backend T>
    requires backend::Context<T>
Result<bool, Error<T>> ActivitySession<T>::input(ref<const view::InputEvent<T>> event) noexcept {
    if (active_ || state_ != ActivityState<T>::resumed) {
        return detail::invalid<T>("Input requires a resumed activity without an active callback");
    }
    const detail::CallbackScope scope(active_);
    return activity_->on_input(event);
}

template<backend::Backend T>
    requires backend::Context<T>
Result<bool, Error<T>> ActivitySession<T>::back() noexcept {
    if (active_ || state_ != ActivityState<T>::resumed) {
        return detail::invalid<T>("Back requires a resumed activity without an active callback");
    }
    const detail::CallbackScope scope(active_);
    return activity_->on_back();
}

} // namespace jl::app
