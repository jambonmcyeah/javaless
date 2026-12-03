#pragma once

#include <backend/contracts/view/input_channel.hpp>

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

struct AParcel;
struct AIBinder;

namespace backend::android17::view {

// Borrowed identity; ordinary copies never retain. A core::owned<InputChannel>
// releases the descriptor, token, and one private state allocation.
class [[clang::trivial_abi]] InputChannel final {
public:
    class [[clang::trivial_abi]] Kind final {
    public:
        [[nodiscard]] static constexpr Kind key() noexcept { return Kind(Value::key); }
        [[nodiscard]] static constexpr Kind motion() noexcept { return Kind(Value::motion); }
        [[nodiscard]] static constexpr Kind focus() noexcept { return Kind(Value::focus); }
        [[nodiscard]] static constexpr Kind capture() noexcept { return Kind(Value::capture); }
        [[nodiscard]] static constexpr Kind drag() noexcept { return Kind(Value::drag); }
        [[nodiscard]] static constexpr Kind touch_mode() noexcept { return Kind(Value::touch_mode); }
        friend constexpr bool operator==(Kind, Kind) noexcept = default;
    private:
        enum class Value : std::uint8_t { key, motion, focus, capture, drag, touch_mode };
        explicit constexpr Kind(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class [[clang::trivial_abi]] Status final {
    public:
        [[nodiscard]] static constexpr Status invalid_state() noexcept { return Status(Value::invalid_state); }
        [[nodiscard]] static constexpr Status invalid_argument() noexcept { return Status(Value::invalid_argument); }
        [[nodiscard]] static constexpr Status malformed_packet() noexcept { return Status(Value::malformed_packet); }
        [[nodiscard]] static constexpr Status unsupported_message() noexcept { return Status(Value::unsupported_message); }
        [[nodiscard]] static constexpr Status socket_failure() noexcept { return Status(Value::socket_failure); }
        [[nodiscard]] static constexpr Status peer_closed() noexcept { return Status(Value::peer_closed); }
        [[nodiscard]] static constexpr Status clock_failure() noexcept { return Status(Value::clock_failure); }
        [[nodiscard]] static constexpr Status parcel_failure() noexcept { return Status(Value::parcel_failure); }
        [[nodiscard]] static constexpr Status allocation_failure() noexcept { return Status(Value::allocation_failure); }
        friend constexpr bool operator==(Status, Status) noexcept = default;
    private:
        enum class Value : std::uint8_t {
            invalid_state, invalid_argument, malformed_packet, unsupported_message,
            socket_failure, peer_closed, clock_failure, parcel_failure, allocation_failure,
        };
        explicit constexpr Status(Value value) noexcept : value_(value) {}
        Value value_;
    };

    struct Error {
        Status code;
        int native_status = 0; // errno or NDK binder_status_t when one exists.
        std::string detail;
    };

    struct Event {
        Kind kind = Kind::key();
        uint32_t seq = 0;
        int32_t event_id = 0;
        int32_t action = 0;
        int32_t key_code = 0;
        int32_t repeat_count = 0;
        int32_t flags = 0;
        uint32_t pointer_count = 0;
        int64_t event_time_ns = 0;
        int64_t consume_time_ns = 0;
        // Motion: first pointer's window coordinates. Drag: supplied drag location.
        float x = 0;
        float y = 0;
        // Focus/capture/touch-mode state, or Drag's isExiting flag.
        bool enabled = false;
    };

    InputChannel() noexcept = default;
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] int descriptor() const noexcept;
    [[nodiscard]] std::string_view name() const noexcept;
    [[nodiscard]] AIBinder* token() const noexcept; // Borrowed until owner release.
    void release() noexcept;

    // Takes a separate FD ownership obligation even on failure. Do not pass an
    // already-owned channel's borrowed descriptor. One allocation per channel.
    [[nodiscard]] static std::expected<core::owned<InputChannel>, Error> adopt_socket(
        int owned_fd, std::string name) noexcept;
    // Native-only factory: exact pinned frame, owned temporaries and cursor
    // rollback on failure. Caller consumes an enclosing typed-object marker.
    [[nodiscard]] static std::expected<core::owned<InputChannel>, Error> from_parcel(
        const AParcel* parcel) noexcept;

    // One delivery remains outstanding until acknowledge accepts that exact
    // sequence/timestamp. Another receive, including callback re-entry, fails.
    [[nodiscard]] std::expected<std::optional<Event>, Error> receive() const noexcept;
    [[nodiscard]] std::expected<void, Error> acknowledge(const Event& event, bool handled) const noexcept;
    [[nodiscard]] std::expected<bool, Error> flush_acknowledgement() const noexcept;
    [[nodiscard]] bool pending_acknowledgement() const noexcept;
    [[nodiscard]] static std::expected<Event, Error> decode_packet(std::span<const std::uint8_t> bytes) noexcept;

private:
    struct State;
    explicit InputChannel(State* state) noexcept : state_(state) {}
    State* state_ = nullptr;
};

static_assert(core::Reference<InputChannel>);
static_assert(backend::contracts::view::InputChannel::Component<InputChannel>);
static_assert(sizeof(InputChannel) == sizeof(void*));
static_assert(!std::is_copy_constructible_v<core::owned<InputChannel>>);

} // namespace backend::android17::view
