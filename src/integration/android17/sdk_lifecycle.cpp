#include "integration/android17/sdk_lifecycle.h"

#include <array>
#include <cstddef>
#include <optional>

namespace execapp {
namespace {

using javaless::ref;
using ActivitySession = javaless::app::ActivitySession<>;
using ActivityState = javaless::app::ActivityState<>;

// Explicit mapping keeps the version backend independent of the public enum's
// representation. These positions follow AOSP's ON_CREATE..ON_DESTROY order.
std::optional<std::size_t> position(ActivityState state) noexcept {
    switch (state) {
        case ActivityState::created: return 0;
        case ActivityState::started: return 1;
        case ActivityState::resumed: return 2;
        case ActivityState::paused: return 3;
        case ActivityState::stopped: return 4;
        case ActivityState::destroyed: return 5;
        case ActivityState::constructed: return std::nullopt;
    }
    return std::nullopt;
}

std::optional<std::size_t> position(LifecycleTarget target) noexcept {
    switch (target) {
        case LifecycleTarget::started: return 1;
        case LifecycleTarget::resumed: return 2;
        case LifecycleTarget::paused: return 3;
        case LifecycleTarget::stopped: return 4;
        case LifecycleTarget::destroyed: return 5;
    }
    return std::nullopt;
}

using Callback = javaless::Status<> (ActivitySession::*)() noexcept;
constexpr std::array<Callback, 6> callbacks{
    nullptr, &ActivitySession::start, &ActivitySession::resume,
    &ActivitySession::pause, &ActivitySession::stop, &ActivitySession::destroy,
};

javaless::Status<> advance(ref<ActivitySession> session, std::size_t first, std::size_t last) noexcept {
    for (auto next = first; next <= last; ++next) {
        if (auto result = (session.get().*callbacks[next])(); !result) {
            return result;
        }
    }
    return {};
}

} // namespace

javaless::Status<> apply_lifecycle_request(ref<ActivitySession> session, LifecycleTarget target) noexcept {
    const auto start = position(session->state());
    const auto finish = position(target);
    if (!finish) {
        return std::unexpected(javaless::Error<>{javaless::ErrorCode<>::invalid_argument(),
                                              "Invalid Android lifecycle target"});
    }
    if (!start) {
        return std::unexpected(javaless::Error<>{javaless::ErrorCode<>::invalid_state(),
                                              "Android lifecycle request preceded activity creation"});
    }
    if (*start == *finish) {
        // Still enter the portable guard: a repeated request during another
        // application callback must not silently bypass re-entry validation.
        return (session.get().*callbacks[*finish])();
    }
    if (*start == 5) {
        return std::unexpected(javaless::Error<>{javaless::ErrorCode<>::invalid_state(),
                                              "A destroyed activity needs a new session"});
    }
    if (*start < *finish) {
        // AOSP only skips resume/pause for an ALREADY started activity moving
        // to stop. Created -> stop takes start, resume, pause, stop.
        if (session->state() == ActivityState::started && target == LifecycleTarget::stopped) {
            return session->stop();
        }
        return advance(session, *start + 1, *finish);
    }
    if (session->state() == ActivityState::paused && target == LifecycleTarget::resumed) {
        return session->resume();
    }
    // AOSP cycles backwards through stop, ON_RESTART, then start onward. The
    // current public SDK represents restart with on_start after on_stop; it
    // does not expose a separate on_restart callback.
    if (auto stopped = advance(session, *start + 1, 4); !stopped) {
        return stopped;
    }
    return advance(session, 1, *finish);
}

// Audited against the same AOSP commit as protocol/android17-lock.json:
// 94b4c163b7dfe5ce3607f7bb8456f9573f7de57d. Complete source and hashes are in
// protocol/lifecycle-sources{,-lock.json}: TransactionExecutor executes the
// helper path excluding its final step, then the final transaction item.
// Combining those callback steps here preserves the order without fabricating
// separate Resume/Pause/Stop transactions or acknowledgements.

} // namespace execapp
