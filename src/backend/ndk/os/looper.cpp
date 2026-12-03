#include <backend/ndk/os/looper.hpp>

#include <utility>

namespace backend::ndk::os {

std::expected<core::owned<Looper>, Looper::Error> Looper::prepare(PrepareMode mode) noexcept {
    auto* looper = ALooper_prepare(mode.value_);
    if (!looper) return std::unexpected(Error{Status::native_failure(), std::nullopt});
    ALooper_acquire(looper);
    return core::owned<Looper>::adopt(Looper{looper});
}

std::expected<core::owned<Looper>, Looper::Error> Looper::retain() const noexcept {
    if (!valid()) return std::unexpected(Error{Status::invalid_state(), std::nullopt});
    ALooper_acquire(looper_);
    return core::owned<Looper>::adopt(*this);
}

Looper Looper::current() noexcept { return Looper{ALooper_forThread()}; }

bool Looper::is_current_thread() const noexcept {
    return looper_ && looper_ == ALooper_forThread();
}

void Looper::release() noexcept {
    if (auto* looper = std::exchange(looper_, nullptr)) ALooper_release(looper);
}

void Looper::copy(Looper& source) noexcept { copy_assign(source); }

void Looper::copy_assign(Looper& source) noexcept {
    auto* next = source.looper_;
    if (next) ALooper_acquire(next);
    release();
    looper_ = next;
}

std::expected<void, Looper::Error> Looper::add_fd(int descriptor, int identifier,
        Events events, void* data) const noexcept {
    if (!valid()) return std::unexpected(Error{Status::invalid_state(), std::nullopt});
    const int result = ALooper_addFd(looper_, descriptor, identifier, events.value_, nullptr, data);
    if (result != 1) return std::unexpected(Error{Status::native_failure(), result});
    return {};
}

std::expected<bool, Looper::Error> Looper::remove_fd(int descriptor) const noexcept {
    if (!valid()) return std::unexpected(Error{Status::invalid_state(), std::nullopt});
    const int result = ALooper_removeFd(looper_, descriptor);
    if (result == 1) return true;
    if (result == 0) return false;
    return std::unexpected(Error{Status::native_failure(), result});
}

std::expected<Looper::PollResult, Looper::Error> Looper::poll_once(int timeout_milliseconds) const noexcept {
    if (!valid()) return std::unexpected(Error{Status::invalid_state(), std::nullopt});
    if (!is_current_thread()) return std::unexpected(Error{Status::wrong_thread(), std::nullopt});
    int descriptor = -1;
    int events = 0;
    void* data = nullptr;
    const int result = ALooper_pollOnce(timeout_milliseconds, &descriptor, &events, &data);
    if (result >= 0) return PollResult{DescriptorEvent{descriptor, result, Events{events}, data}};
    switch (result) {
        case ALOOPER_POLL_WAKE: return PollResult{Wake{}};
        case ALOOPER_POLL_TIMEOUT: return PollResult{Timeout{}};
        case ALOOPER_POLL_CALLBACK: return PollResult{Callbacks{}};
        default: return std::unexpected(Error{Status::native_failure(), result});
    }
}

std::expected<void, Looper::Error> Looper::wake() const noexcept {
    if (!valid()) return std::unexpected(Error{Status::invalid_state(), std::nullopt});
    ALooper_wake(looper_);
    return {};
}

} // namespace backend::ndk::os
