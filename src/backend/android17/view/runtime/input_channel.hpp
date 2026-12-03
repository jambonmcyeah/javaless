#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>

struct AParcel;
struct AIBinder;

namespace backend::android17::view::detail {

enum class InputEventKind {
    Key,
    Motion,
    Focus,
    Capture,
    Drag,
    TouchMode,
};

struct InputEvent {
    InputEventKind kind = InputEventKind::Key;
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

const char* inputEventName(InputEventKind kind);

class InputChannel {
public:
    using Callback = std::function<bool(const InputEvent&)>;

    InputChannel() = default;
    ~InputChannel();
    InputChannel(const InputChannel&) = delete;
    InputChannel& operator=(const InputChannel&) = delete;
    InputChannel(InputChannel&& other) noexcept;
    InputChannel& operator=(InputChannel&& other) noexcept;

    // Consumes initialized InputChannel contents, including its internal
    // initialized marker and size-framed InputChannelCore. The caller consumes
    // any enclosing writeTypedObject presence marker. On failure, rewinds the
    // Parcel and leaves this channel unchanged. Android-only implementation.
    bool readFromParcel(const AParcel* parcel, std::string* error);

    // Takes ownership even on failure. Useful for receiving an already-owned
    // socket, and for testing the real transport with AF_UNIX/SOCK_SEQPACKET.
    // Validates socket type and enables O_NONBLOCK and FD_CLOEXEC.
    bool adoptSocket(int owned_fd, std::string name, std::string* error);

    int fd() const { return fd_; }
    AIBinder* token() const { return token_; }  // Borrowed; valid while this channel lives.
    const std::string& name() const { return name_; }
    bool wantsWrite() const { return !pending_acks_.empty(); }
    void reset();

    // Consumes at most 256 available packets per call. Each valid event gets a
    // FINISHED packet with the original sequence, callback's handled result,
    // and a CLOCK_MONOTONIC consume timestamp. No batching or resampling.
    // EAGAIN is not an error. Poll POLLOUT as well as POLLIN while wantsWrite().
    // Callback must not destroy/reset/replace this channel. Wrong-direction,
    // unknown, truncated, and malformed messages return an explicit error.
    bool drain(const Callback& callback, std::string* error);

private:
    bool flushAcknowledgements(std::string* error);

    int fd_ = -1;
    AIBinder* token_ = nullptr;
    std::string name_;
    std::deque<std::array<uint8_t, 24>> pending_acks_;
};

}  // namespace backend::android17::view::detail
