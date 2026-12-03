#pragma once

#include <backend/contracts/os/looper.hpp>
#include <backend/selected.hpp>

#include <chrono>
#include <expected>
#include <limits>
#include <optional>

namespace sdk::os {

// A non-owning, pointer-sized view. Keep an owner alive while another thread uses
// a view to register descriptors or wake a poll. Ordinary view copies do not retain.
template<backend::contracts::os::Looper::Provider T = backend::DefaultBackend>
class [[clang::trivial_abi]] Looper final {
    using Native = typename T::Looper;

public:
    Looper() noexcept = default;
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return backend_.valid(); }
    [[nodiscard, clang::always_inline]] bool is_current_thread() const noexcept { return backend_.is_current_thread(); }
    [[clang::always_inline]] void release() noexcept { backend_.release(); }

    [[clang::always_inline]] void copy(Looper& source) noexcept
        requires requires(Native& destination, Native& input) {
            { destination.copy(input) } noexcept -> std::same_as<void>;
        } {
        backend_.copy(source.backend_);
    }
    [[clang::always_inline]] void copy_assign(Looper& source) noexcept
        requires requires(Native& destination, Native& input) {
            { destination.copy_assign(input) } noexcept -> std::same_as<void>;
        } {
        backend_.copy_assign(source.backend_);
    }

    // Reuses the calling thread's Looper if present. Preparation cannot change
    // an existing Looper's mode; one created for callbacks only may reject add_fd.
    [[nodiscard]] static std::expected<core::owned<Looper>, typename Native::Error> prepare() noexcept {
        auto looper = Native::prepare(Native::PrepareMode::allow_non_callbacks());
        if (!looper) return std::unexpected(looper.error());
        return core::owned<Looper>::adopt(Looper{looper->detach()});
    }

    // Borrow lasts while the native thread association or another owner survives.
    [[nodiscard, clang::always_inline]] static Looper current() noexcept { return Looper{Native::current()}; }
    [[nodiscard]] std::expected<core::owned<Looper>, typename Native::Error> retain() const noexcept {
        auto looper = backend_.retain();
        if (!looper) return std::unexpected(looper.error());
        return core::owned<Looper>::adopt(Looper{looper->detach()});
    }

    // Monitors borrowed descriptors without a callback. Replaces any registration
    // for the same descriptor. The caller owns removal, I/O, and userdata lifetime.
    [[nodiscard]] std::expected<void, typename Native::Error> add_fd(int descriptor,
            int identifier, typename Native::Events events, void* data = nullptr) const noexcept {
        const auto interests = Native::Events::input() | Native::Events::output();
        if (descriptor < 0 || identifier < 0 || events == Native::Events::none() ||
                (events | interests) != interests) {
            return std::unexpected(typename Native::Error{Native::Status::invalid_argument(), std::nullopt});
        }
        return backend_.add_fd(descriptor, identifier, events, data);
    }

    // true means a registration was removed; false means it was absent.
    // Coordinate with the polling thread before freeing userdata or reusing a
    // descriptor: it may already have received an event for the old registration.
    [[nodiscard]] std::expected<bool, typename Native::Error> remove_fd(int descriptor) const noexcept {
        if (descriptor < 0) {
            return std::unexpected(typename Native::Error{Native::Status::invalid_argument(), std::nullopt});
        }
        return backend_.remove_fd(descriptor);
    }

    // nullopt waits indefinitely; zero polls immediately. A wake can coincide with
    // ANY result, including a ready descriptor or callbacks from another native
    // subsystem. Check stop/cancellation state after every return before polling again.
    [[nodiscard]] std::expected<typename Native::PollResult, typename Native::Error> poll_once(
            std::optional<std::chrono::milliseconds> timeout = std::nullopt) const noexcept {
        int milliseconds = -1;
        if (timeout) {
            if (timeout->count() < 0 || timeout->count() > std::numeric_limits<int>::max()) {
                return std::unexpected(typename Native::Error{Native::Status::invalid_argument(), std::nullopt});
            }
            milliseconds = static_cast<int>(timeout->count());
        }
        return backend_.poll_once(milliseconds);
    }

    [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> wake() const noexcept {
        return backend_.wake();
    }

private:
    explicit Looper(Native looper) noexcept : backend_(looper) {
        static_assert(sizeof(Looper) == sizeof(Native));
    }
    Native backend_;
};

} // namespace sdk::os
