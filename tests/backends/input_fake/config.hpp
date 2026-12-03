#pragma once

#include <backend/contracts/view/input_channel.hpp>

#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace input_fake {

class Code final {
public:
    // Runtime factories intentionally satisfy the contract without constexpr.
    static Code invalid_state() noexcept { return Code(1); }
    static Code invalid_argument() noexcept { return Code(2); }
    static Code native_failure() noexcept { return Code(3); }
    friend bool operator==(Code, Code) noexcept = default;
private:
    explicit Code(int value) noexcept : value_(value) {}
    int value_;
};

struct Failure {
    Code code;
    int native_status;
    std::string detail;
};

struct Record { int identity; };

struct State {
    std::vector<Record> events;
    std::vector<std::string> calls;
    std::vector<std::pair<int, bool>> acknowledgements;
    std::size_t next = 0;
    std::optional<Failure> receive_error;
    std::optional<Failure> acknowledgement_error;
    std::optional<Failure> flush_error;
    std::optional<Record> delivery;
    bool pending = false;
    bool blocked = false;
    bool block_after_ack = false;
    int release_count = 0;
    int descriptor = 99;
    std::string name = "fake provider";
};

// No OS API or production backend appears in this provider. The stack-owned
// state records release obligations without requiring a native resource.
class Native final {
public:
    using Status = Code;
    using Error = Failure;
    using Event = Record;

    Native() noexcept = default;
    explicit Native(State& state) noexcept : state_(&state) {}
    void release() noexcept {
        if (auto* previous = std::exchange(state_, nullptr)) ++previous->release_count;
    }
    bool valid() const noexcept { return state_ != nullptr; }
    int descriptor() const noexcept { return state_ ? state_->descriptor : -1; }
    std::string_view name() const noexcept { return state_ ? state_->name : std::string_view{}; }
    bool pending_acknowledgement() const noexcept { return state_ && state_->pending; }

    static inline State* adoption_state = nullptr;
    static std::expected<core::owned<Native>, Error> adopt_socket(int descriptor, std::string name) noexcept {
        if (!adoption_state || descriptor < 0) {
            return std::unexpected(Error{Code::invalid_argument(), descriptor, "fake adoption rejected"});
        }
        adoption_state->descriptor = descriptor;
        adoption_state->name = std::move(name);
        return core::owned<Native>::adopt(Native{*std::exchange(adoption_state, nullptr)});
    }

    std::expected<bool, Error> flush_acknowledgement() const noexcept {
        state_->calls.emplace_back("flush");
        if (state_->flush_error) return std::unexpected(*state_->flush_error);
        if (state_->pending && state_->blocked) return false;
        state_->pending = false;
        return true;
    }
    std::expected<std::optional<Event>, Error> receive() const noexcept {
        state_->calls.emplace_back("receive");
        if (state_->pending || state_->delivery) return std::unexpected(Error{Code::invalid_state(), 7, "receive before ACK"});
        if (state_->receive_error) return std::unexpected(*state_->receive_error);
        if (state_->next == state_->events.size()) return std::optional<Event>{};
        state_->delivery = state_->events[state_->next++];
        return state_->delivery;
    }
    std::expected<void, Error> acknowledge(const Event& event, bool handled) const noexcept {
        state_->calls.emplace_back("ack");
        if (!state_->delivery || event.identity != state_->delivery->identity) {
            return std::unexpected(Error{Code::invalid_argument(), 8, "ACK does not match delivery"});
        }
        state_->acknowledgements.emplace_back(event.identity, handled);
        state_->delivery.reset();
        state_->pending = state_->block_after_ack || state_->acknowledgement_error.has_value();
        if (state_->acknowledgement_error) return std::unexpected(*state_->acknowledgement_error);
        return {};
    }
private:
    State* state_ = nullptr;
};

struct Provider final {
    using InputChannel = Native;
    using Audio = int; // An unrelated invalid component must not disable input.
};

static_assert(backend::contracts::view::InputChannel::Component<Native>);
static_assert(backend::contracts::view::InputChannel::Provider<Provider>);

} // namespace input_fake

namespace backend { using DefaultBackend = input_fake::Provider; }
