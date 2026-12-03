#pragma once

#include <javaless/app/activity.hpp>

#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace jl::app {

class [[clang::trivial_abi]] ActivityState final {
public:
    [[nodiscard]] static constexpr ActivityState constructed() noexcept { return ActivityState(Value::constructed); }
    [[nodiscard]] static constexpr ActivityState created() noexcept { return ActivityState(Value::created); }
    [[nodiscard]] static constexpr ActivityState started() noexcept { return ActivityState(Value::started); }
    [[nodiscard]] static constexpr ActivityState resumed() noexcept { return ActivityState(Value::resumed); }
    [[nodiscard]] static constexpr ActivityState paused() noexcept { return ActivityState(Value::paused); }
    [[nodiscard]] static constexpr ActivityState stopped() noexcept { return ActivityState(Value::stopped); }
    [[nodiscard]] static constexpr ActivityState destroyed() noexcept { return ActivityState(Value::destroyed); }
    [[clang::always_inline]] friend inline constexpr bool operator==(ActivityState, ActivityState) noexcept = default;

private:
    enum class Value { constructed, created, started, resumed, paused, stopped, destroyed };
    explicit constexpr ActivityState(Value value) noexcept : value_(value) {}
    Value value_;
};

// These diagnostics refer to static strings. Application/backend failures keep
// their own exported error type in the other alternative of the session error.
struct LifecycleFailure {
    semantic::ErrorCode code;
    std::string_view message;
};

// A non-owning lifecycle dispatcher, not a resource handle. The application and
// the platform state referenced by Context must outlive it. Calls are serialized
// on the application thread; re-entry from a callback is rejected. Successful
// intermediate callbacks are committed even when a subsequent callback fails.
template<backend::Backend T = DefaultBackend>
    requires backend::ContextProvider<T>
class ActivitySession final {
public:
    using CallbackError = typename content::Context<T>::Error;
    using Error = std::variant<LifecycleFailure, CallbackError>;
    template<class Value> using Result = std::expected<Value, Error>;
    using Status = Result<void>;

    ActivitySession(Activity<T>& activity, content::Context<T> context) noexcept
        : activity_(activity), context_(context) {}
    ActivitySession(const ActivitySession&) = delete;
    ActivitySession& operator=(const ActivitySession&) = delete;
    ActivitySession(ActivitySession&&) = delete;
    ActivitySession& operator=(ActivitySession&&) = delete;

    [[nodiscard, clang::always_inline]] inline ActivityState state() const noexcept { return state_; }

    [[nodiscard]] Status create() noexcept {
        if (active_ || state_ != ActivityState::constructed()) {
            return invalid("Activity creation requires a new session without an active callback");
        }
        const CallbackScope scope(active_);
        if (auto result = callback_result(activity_.on_create(context_)); !result) return result;
        state_ = ActivityState::created();
        return {};
    }

    [[nodiscard]] Status start() noexcept {
        if (active_) return invalid("Lifecycle callback re-entry is not allowed");
        const CallbackScope scope(active_);
        return start_impl();
    }

    [[nodiscard]] Status resume() noexcept {
        if (active_) return invalid("Lifecycle callback re-entry is not allowed");
        const CallbackScope scope(active_);
        if (state_ == ActivityState::resumed()) return {};
        if (state_ == ActivityState::created() || state_ == ActivityState::stopped()) {
            if (auto result = start_impl(); !result) return result;
        }
        if (state_ != ActivityState::started() && state_ != ActivityState::paused()) {
            return invalid("Activity resume requires a started or paused activity");
        }
        if (auto result = callback_result(activity_.on_resume()); !result) return result;
        state_ = ActivityState::resumed();
        return {};
    }

    [[nodiscard]] Status pause() noexcept {
        if (active_) return invalid("Lifecycle callback re-entry is not allowed");
        const CallbackScope scope(active_);
        return pause_impl();
    }

    [[nodiscard]] Status stop() noexcept {
        if (active_) return invalid("Lifecycle callback re-entry is not allowed");
        const CallbackScope scope(active_);
        return stop_impl();
    }

    [[nodiscard]] Status destroy() noexcept {
        if (active_) return invalid("Lifecycle callback re-entry is not allowed");
        const CallbackScope scope(active_);
        if (state_ == ActivityState::destroyed()) return {};
        if (state_ == ActivityState::constructed()) {
            return invalid("Activity destruction requires successful creation");
        }
        if (state_ != ActivityState::created() && state_ != ActivityState::stopped()) {
            if (auto result = stop_impl(); !result) return result;
        }
        if (auto result = callback_result(activity_.on_destroy()); !result) return result;
        state_ = ActivityState::destroyed();
        return {};
    }

    [[nodiscard]] Status draw(graphics::RgbaFrame<T> frame) noexcept {
        if (active_ || state_ == ActivityState::constructed() ||
            state_ == ActivityState::stopped() || state_ == ActivityState::destroyed()) {
            return invalid("Drawing requires a visible activity without an active callback");
        }
        if (!frame.valid()) {
            return invalid("RGBA frame dimensions, stride, or storage are invalid",
                           semantic::ErrorCode::invalid_argument());
        }
        const CallbackScope scope(active_);
        return callback_result(activity_.on_draw(frame));
    }

    [[nodiscard]] Result<bool> input(const view::InputEvent& event) noexcept {
        if (active_ || state_ != ActivityState::resumed()) {
            return invalid("Input requires a resumed activity without an active callback");
        }
        const CallbackScope scope(active_);
        return callback_result(activity_.on_input(event));
    }

    [[nodiscard]] Result<bool> back() noexcept {
        if (active_ || state_ != ActivityState::resumed()) {
            return invalid("Back requires a resumed activity without an active callback");
        }
        const CallbackScope scope(active_);
        return callback_result(activity_.on_back());
    }

private:
    class CallbackScope final {
    public:
        explicit CallbackScope(bool& active) noexcept : active_(active) { active_ = true; }
        ~CallbackScope() noexcept { active_ = false; }
        CallbackScope(const CallbackScope&) = delete;
        CallbackScope& operator=(const CallbackScope&) = delete;
    private:
        bool& active_;
    };

    [[nodiscard]] static std::unexpected<Error> invalid(
        std::string_view message,
        semantic::ErrorCode code = semantic::ErrorCode::invalid_state()) noexcept {
        return std::unexpected(Error{std::in_place_index<0>, LifecycleFailure{code, message}});
    }

    template<class Value>
    [[nodiscard]] static Result<Value> callback_result(std::expected<Value, CallbackError> result) noexcept {
        if (!result) {
            return std::unexpected(Error{std::in_place_index<1>, std::move(result.error())});
        }
        if constexpr (std::is_void_v<Value>) return {};
        else return std::move(*result);
    }

    [[nodiscard]] Status start_impl() noexcept {
        if (state_ == ActivityState::started()) return {};
        if (state_ != ActivityState::created() && state_ != ActivityState::stopped()) {
            return invalid("Activity start requires a created or stopped activity");
        }
        if (auto result = callback_result(activity_.on_start()); !result) return result;
        state_ = ActivityState::started();
        return {};
    }

    [[nodiscard]] Status pause_impl() noexcept {
        if (state_ == ActivityState::paused()) return {};
        if (state_ != ActivityState::resumed()) {
            return invalid("Activity pause requires a resumed activity");
        }
        if (auto result = callback_result(activity_.on_pause()); !result) return result;
        state_ = ActivityState::paused();
        return {};
    }

    [[nodiscard]] Status stop_impl() noexcept {
        if (state_ == ActivityState::stopped()) return {};
        if (state_ == ActivityState::resumed()) {
            if (auto result = pause_impl(); !result) return result;
        }
        if (state_ != ActivityState::started() && state_ != ActivityState::paused()) {
            return invalid("Activity stop requires a started, resumed, or paused activity");
        }
        if (auto result = callback_result(activity_.on_stop()); !result) return result;
        state_ = ActivityState::stopped();
        return {};
    }

    Activity<T>& activity_;
    content::Context<T> context_;
    ActivityState state_ = ActivityState::constructed();
    bool active_ = false;
};

template<backend::Backend T>
    requires backend::ContextProvider<T>
ActivitySession(Activity<T>&, content::Context<T>) -> ActivitySession<T>;

} // namespace jl::app
