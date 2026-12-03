#pragma once

#include <backend/contracts/view/input_channel.hpp>
#include <backend/selected.hpp>

#include <cstddef>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace sdk::view {

// Copying this view borrows identity only. Keep an owner alive and serialize
// channel operations. A callback must not release or replace that owner.
template<backend::contracts::view::InputChannel::Provider T = backend::DefaultBackend>
class [[clang::trivial_abi]] InputChannel final {
    using Native = typename T::InputChannel;
    template<backend::contracts::view::InputChannel::Callback<typename Native::Event> Function>
    using DispatchError = std::variant<typename Native::Error,
        typename std::invoke_result_t<Function&, const typename Native::Event&>::error_type>;

public:
    InputChannel() noexcept = default;
    [[clang::always_inline]] explicit InputChannel(Native native) noexcept : native_(native) {}
    [[nodiscard]] static std::expected<core::owned<InputChannel>, typename Native::Error> adopt_socket(
            int owned_fd, std::string name = {}) noexcept {
        auto owner = Native::adopt_socket(owned_fd, std::move(name));
        if (!owner) return std::unexpected(std::move(owner.error()));
        return core::owned<InputChannel>::adopt(InputChannel{owner->detach()});
    }
    [[clang::always_inline]] void release() noexcept { native_.release(); }
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return native_.valid(); }
    [[nodiscard, clang::always_inline]] int descriptor() const noexcept { return native_.descriptor(); }
    [[nodiscard, clang::always_inline]] std::string_view name() const noexcept { return native_.name(); }
    [[nodiscard, clang::always_inline]] bool pending_acknowledgement() const noexcept {
        return native_.pending_acknowledgement();
    }

    // Callback arguments borrow an event for that call. Recoverable callback
    // errors keep their exact type at variant index 1; native failures use index
    // 0, even when both alternatives have the same type. ACK failure takes
    // precedence if both callback and native acknowledgement fail.
    template<backend::contracts::view::InputChannel::Callback<typename Native::Event> Function>
    [[nodiscard]] std::expected<std::size_t, DispatchError<Function>> drain(
            Function&& callback, std::size_t max_events = 256) const noexcept {
        using Failure = DispatchError<Function>;
        const auto native_failure = [](typename Native::Error error) noexcept {
            return std::unexpected(Failure{std::in_place_index<0>, std::move(error)});
        };
        if (!valid()) {
            return native_failure(typename Native::Error{Native::Status::invalid_state(), 0,
                                                        "Input channel is empty"});
        }
        if (max_events == 0) {
            return native_failure(typename Native::Error{Native::Status::invalid_argument(), 0,
                                                        "Input dispatch budget must be positive"});
        }
        auto flushed = native_.flush_acknowledgement();
        if (!flushed) return native_failure(std::move(flushed.error()));
        if (!*flushed) return 0;
        std::size_t processed = 0;
        while (processed < max_events) {
            auto received = native_.receive();
            if (!received) return native_failure(std::move(received.error()));
            if (!*received) return processed;
            const auto& event = **received;
            auto handled = std::invoke(callback, event);
            auto acknowledged = native_.acknowledge(event, handled && *handled);
            if (!acknowledged) return native_failure(std::move(acknowledged.error()));
            ++processed;
            if (!handled) return std::unexpected(Failure{std::in_place_index<1>, std::move(handled.error())});
            if (native_.pending_acknowledgement()) return processed;
        }
        return processed;
    }

private:
    Native native_{};
};

} // namespace sdk::view
