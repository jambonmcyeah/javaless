#pragma once

#include <javaless/view/input_event.hpp>

#include <array>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>

struct AParcel;
struct AIBinder;

namespace execapp {

enum class InputEventKind { Key, Motion, Focus, Capture, Drag, TouchMode };

struct InputEvent {
    InputEventKind kind = InputEventKind::Key;
    std::uint32_t seq = 0;
    std::int32_t event_id = 0;
    std::int32_t action = 0;
    std::int32_t key_code = 0;
    std::int32_t scan_code = 0;
    std::int32_t repeat_count = 0;
    std::int32_t flags = 0;
    std::int32_t device_id = 0;
    std::int32_t display_id = 0;
    std::uint32_t source = 0;
    std::int32_t meta_state = 0;
    std::int32_t action_button = 0;
    std::int32_t button_state = 0;
    std::int32_t edge_flags = 0;
    std::uint8_t classification = 0;
    std::uint32_t pointer_count = 0;
    std::uint32_t action_index = 0;
    std::int64_t event_time_ns = 0;
    std::int64_t down_time_ns = 0;
    std::int64_t consume_time_ns = 0;
    float x_precision = 0;
    float y_precision = 0;
    std::optional<jl::view::MotionEvent::CursorPosition> cursor_position;
    std::array<jl::view::MotionPointer, jl::view::max_motion_pointers> pointers{};
    // Motion: derived aliases of pointers[0].coordinates. Drag: supplied location.
    float x = 0;
    float y = 0;
    // Focus/capture/touch-mode state, or Drag's isExiting flag.
    bool enabled = false;
};

class [[clang::trivial_abi]] InputErrorCode final {
public:
    [[nodiscard]] static constexpr InputErrorCode malformed_packet() noexcept { return InputErrorCode(Value::malformed_packet); }
    [[nodiscard]] static constexpr InputErrorCode unsupported_message() noexcept { return InputErrorCode(Value::unsupported_message); }
    [[nodiscard]] static constexpr InputErrorCode invalid_channel() noexcept { return InputErrorCode(Value::invalid_channel); }
    [[nodiscard]] static constexpr InputErrorCode socket_failure() noexcept { return InputErrorCode(Value::socket_failure); }
    [[nodiscard]] static constexpr InputErrorCode peer_closed() noexcept { return InputErrorCode(Value::peer_closed); }
    [[nodiscard]] static constexpr InputErrorCode clock_failure() noexcept { return InputErrorCode(Value::clock_failure); }
    [[nodiscard]] static constexpr InputErrorCode parcel_failure() noexcept { return InputErrorCode(Value::parcel_failure); }
    [[nodiscard]] static constexpr InputErrorCode callback_failure() noexcept { return InputErrorCode(Value::callback_failure); }
    friend constexpr bool operator==(InputErrorCode, InputErrorCode) noexcept = default;
private:
    enum class Value : std::uint8_t {
        malformed_packet, unsupported_message, invalid_channel, socket_failure,
        peer_closed, clock_failure, parcel_failure, callback_failure,
    };
    explicit constexpr InputErrorCode(Value value) noexcept : value_(value) {}
    Value value_;
};

struct InputError {
    InputErrorCode code;
    // errno for socket/clock failures; binder_status_t for NDK failures.
    int native_status = 0;
    std::string detail;
};

template<class T>
using InputResult = std::expected<T, InputError>;

// Android 17's pinned private InputTransport layout only. Decoding neither
// borrows packet storage nor sends ACKs. Unknown actions remain unhandled in
// SDK translation, while malformed sizes, IDs and axis storage are rejected.
[[nodiscard]] InputResult<InputEvent> decode_input_packet(std::span<const std::uint8_t> packet) noexcept;
[[nodiscard]] const char* inputEventName(InputEventKind kind) noexcept;

class InputChannel {
public:
    // A recoverable callback failure still acknowledges this packet as
    // unhandled, then returns that error. Boolean-returning legacy callbacks
    // convert directly to a successful expected result. Callbacks must not
    // throw, or destroy/reset/replace their channel; unexpected exceptions
    // terminate at the nonthrowing dispatch boundary.
    using Callback = std::function<InputResult<bool>(const InputEvent&)>;

    InputChannel() noexcept = default;
    ~InputChannel() noexcept;
    InputChannel(const InputChannel&) = delete;
    InputChannel& operator=(const InputChannel&) = delete;
    InputChannel(InputChannel&& other) noexcept;
    InputChannel& operator=(InputChannel&& other) noexcept;

    // Reads initialized contents (caller consumes an enclosing typed-object
    // marker). Failure rewinds the Parcel and leaves this channel unchanged.
    [[nodiscard]] InputResult<void> read_from_parcel(const AParcel* parcel) noexcept;
    // Takes FD ownership even on failure; requires AF_UNIX/SOCK_SEQPACKET.
    [[nodiscard]] InputResult<void> adopt_socket(int owned_fd, std::string name) noexcept;
    [[nodiscard]] InputResult<void> drain_events(const Callback& callback) noexcept;

    // Compatibility facades for legacy runtime callers. New callers use the
    // typed operations above; these retain their diagnostic output convention.
    [[nodiscard]] bool readFromParcel(const AParcel* parcel, std::string* error) noexcept;
    [[nodiscard]] bool adoptSocket(int owned_fd, std::string name, std::string* error) noexcept;
    [[nodiscard]] bool drain(const Callback& callback, std::string* error) noexcept;

    [[nodiscard]] int fd() const noexcept { return fd_; }
    [[nodiscard]] AIBinder* token() const noexcept { return token_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] bool wantsWrite() const noexcept { return pending_ack_.has_value(); }
    void reset() noexcept;

    // At most 256 packets per drain; no batching or resampling. Each accepted
    // packet gets FINISHED with its sequence, handled state and consume time.
    // EAGAIN retains the single pending ACK and stops further consumption.
    // Poll POLLOUT alongside POLLIN while wantsWrite().
private:
    [[nodiscard]] InputResult<void> flush_acknowledgement() noexcept;

    int fd_ = -1;
    AIBinder* token_ = nullptr;
    std::string name_;
    std::optional<std::array<std::uint8_t, 24>> pending_ack_;
};

} // namespace execapp
