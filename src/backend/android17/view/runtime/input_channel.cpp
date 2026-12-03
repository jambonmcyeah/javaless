#include "backend/android17/view/runtime/input_channel.hpp"

#if defined(__ANDROID__)
#include <backend/ndk/os/parcel.hpp>
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#endif

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <utility>

namespace backend::android17::view::detail {
namespace {

// Private protocol pinned to android-17.0.0_r1, not an NDK-stable API:
// frameworks/native/include/input/InputTransport.h
// frameworks/native/include/input/Input.h
// frameworks/native/libs/input/tests/StructLayout_test.cpp
// https://android.googlesource.com/platform/frameworks/native/+/android-17.0.0_r1/
// The upstream layout test fixes header=8, key=96, motion prefix=160,
// motion pointer=144, finished=16, focus/capture/touch-mode=8, and drag=16.
constexpr std::size_t kHeaderSize = 8;
constexpr std::size_t kMotionPrefixSize = 160;
constexpr std::size_t kMotionPointerSize = 144;
constexpr uint32_t kMaxPointers = 16;
constexpr uint32_t kMaxAxes = 30;
constexpr std::size_t kMaxPacketSize = 2472;
constexpr std::size_t kDrainBudget = 256;

enum class WireType : uint32_t {
    Key = 0,
    Motion = 1,
    Finished = 2,
    Focus = 3,
    Capture = 4,
    Drag = 5,
    Timeline = 6,
    TouchMode = 7,
};

[[nodiscard]] std::unexpected<InputError> fail(InputErrorCode code, std::string detail,
                                               int native_status = 0) noexcept {
    return std::unexpected(InputError{code, native_status, std::move(detail)});
}

[[nodiscard]] std::unexpected<InputError> malformed(std::string detail) noexcept {
    return fail(InputErrorCode::malformed_packet(), std::move(detail));
}

[[nodiscard]] bool compatible(InputResult<void> result, std::string* error) noexcept {
    if (result) return true;
    if (error != nullptr) {
        *error = result.error().detail;
        if (result.error().native_status != 0) {
            *error += " (native status " + std::to_string(result.error().native_status) + ')';
        }
    }
    return false;
}

uint32_t load32(const uint8_t* data) noexcept {
    return static_cast<uint32_t>(data[0]) |
           (static_cast<uint32_t>(data[1]) << 8) |
           (static_cast<uint32_t>(data[2]) << 16) |
           (static_cast<uint32_t>(data[3]) << 24);
}

uint64_t load64(const uint8_t* data) noexcept {
    return static_cast<uint64_t>(load32(data)) |
           (static_cast<uint64_t>(load32(data + 4)) << 32);
}

int32_t load_signed32(const uint8_t* data) noexcept {
    const uint32_t bits = load32(data);
    int32_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

int64_t load_signed64(const uint8_t* data) noexcept {
    const uint64_t bits = load64(data);
    int64_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

float load_float(const uint8_t* data) noexcept {
    static_assert(sizeof(float) == 4, "InputTransport requires 32-bit floats");
    const uint32_t bits = load32(data);
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

void store32(uint8_t* data, uint32_t value) noexcept {
    for (unsigned int i = 0; i < 4; ++i) data[i] = static_cast<uint8_t>(value >> (8 * i));
}

void store64(uint8_t* data, uint64_t value) noexcept {
    for (unsigned int i = 0; i < 8; ++i) data[i] = static_cast<uint8_t>(value >> (8 * i));
}

unsigned int count_bits(uint64_t bits) noexcept {
    unsigned int count = 0;
    while (bits != 0) {
        bits &= bits - 1;
        ++count;
    }
    return count;
}

[[nodiscard]] InputResult<void> size_is(std::size_t actual, std::size_t expected) noexcept {
    if (actual == expected) return {};
    return malformed("InputTransport packet size " + std::to_string(actual) +
                     " does not match expected " + std::to_string(expected));
}

[[nodiscard]] InputResult<int64_t> monotonic_time() noexcept {
    timespec time{};
    if (clock_gettime(CLOCK_MONOTONIC, &time) != 0) {
        return fail(InputErrorCode::clock_failure(), "clock_gettime for input consume time", errno);
    }
    return static_cast<int64_t>(time.tv_sec) * 1000000000LL + time.tv_nsec;
}

} // namespace

InputResult<InputEvent> decode_input_packet(std::span<const uint8_t> bytes) noexcept {
    const auto* packet = bytes.data();
    const auto size = bytes.size();
    InputEvent event;
    if (size < kHeaderSize) return malformed("truncated InputTransport header");
    const uint32_t type_value = load32(packet);
    event.seq = load32(packet + 4);
    if (event.seq == 0) return malformed("InputTransport event has reserved sequence zero");
    const uint8_t* body = packet + kHeaderSize;
    const auto type = static_cast<WireType>(type_value);
    switch (type) {
        case WireType::Key:
            if (auto result = size_is(size, kHeaderSize + 96); !result) return std::unexpected(result.error());
            event.kind = InputEventKind::Key;
            event.event_id = load_signed32(body);
            event.event_time_ns = load_signed64(body + 8);
            event.action = load_signed32(body + 60);
            event.flags = load_signed32(body + 64);
            event.key_code = load_signed32(body + 68);
            event.repeat_count = load_signed32(body + 80);
            return event;
        case WireType::Motion: {
            if (size < kHeaderSize + kMotionPrefixSize) {
                return malformed("truncated InputTransport motion prefix");
            }
            const uint32_t count = load32(body + 4);
            if (count == 0 || count > kMaxPointers) {
                return malformed("InputTransport pointer count is outside 1..16");
            }
            if (auto result = size_is(size, kHeaderSize + kMotionPrefixSize + count * kMotionPointerSize); !result) {
                return std::unexpected(result.error());
            }
            event.kind = InputEventKind::Motion;
            event.event_id = load_signed32(body);
            event.event_time_ns = load_signed64(body + 8);
            event.action = load_signed32(body + 60);
            event.flags = load_signed32(body + 68);
            event.pointer_count = count;
            const uint32_t action = static_cast<uint32_t>(event.action) & 0xff;
            const uint32_t action_pointer = (static_cast<uint32_t>(event.action) >> 8) & 0xff;
            if ((action == 5 || action == 6) && action_pointer >= count) {
                return malformed("motion pointer action index exceeds pointer count");
            }
            uint32_t pointer_ids = 0;
            for (uint32_t i = 0; i < count; ++i) {
                const uint8_t* pointer = body + kMotionPrefixSize + i * kMotionPointerSize;
                const int32_t id = load_signed32(pointer);
                if (id < 0 || id > 31 || (pointer_ids & (uint32_t{1} << id)) != 0) {
                    return malformed("invalid or duplicate motion pointer ID");
                }
                pointer_ids |= uint32_t{1} << id;
                if (count_bits(load64(pointer + 8)) > kMaxAxes || pointer[136] > 1) {
                    return malformed("invalid motion axis count or resampled boolean");
                }
            }
            const uint8_t* first = body + kMotionPrefixSize;
            const uint64_t axes = load64(first + 8);
            // Android BitSet64 numbers axis zero from the most-significant bit.
            const bool has_x = (axes & (uint64_t{1} << 63)) != 0;
            const bool has_y = (axes & (uint64_t{1} << 62)) != 0;
            const float x = has_x ? load_float(first + 16) : 0;
            const float y = has_y ? load_float(first + 16 + (has_x ? 4 : 0)) : 0;
            // Match the serialized ui::Transform getters: x' = dsdx*x +
            // dtdx*y + tx, y' = dtdy*x + dsdy*y + ty. Transform::set() uses
            // differently ordered parameter names; do not infer this from them.
            event.x = load_float(body + 96) * x + load_float(body + 100) * y + load_float(body + 112);
            event.y = load_float(body + 104) * x + load_float(body + 108) * y + load_float(body + 116);
            return event;
        }
        case WireType::Focus:
        case WireType::Capture:
        case WireType::TouchMode:
            if (auto result = size_is(size, kHeaderSize + 8); !result) return std::unexpected(result.error());
            if (body[4] > 1) return malformed("invalid InputTransport state boolean");
            event.kind = type == WireType::Focus ? InputEventKind::Focus :
                          type == WireType::Capture ? InputEventKind::Capture :
                                                     InputEventKind::TouchMode;
            event.event_id = load_signed32(body);
            event.enabled = body[4] != 0;
            return event;
        case WireType::Drag:
            if (auto result = size_is(size, kHeaderSize + 16); !result) return std::unexpected(result.error());
            if (body[12] > 1) return malformed("invalid InputTransport drag boolean");
            event.kind = InputEventKind::Drag;
            event.event_id = load_signed32(body);
            event.x = load_float(body + 4);
            event.y = load_float(body + 8);
            event.enabled = body[12] != 0;
            return event;
        case WireType::Finished:
        case WireType::Timeline:
            return fail(InputErrorCode::unsupported_message(), "publisher-side FINISHED/TIMELINE on consumer input socket");
    }
    return fail(InputErrorCode::unsupported_message(), "unsupported InputTransport message type " + std::to_string(type_value));
}

const char* inputEventName(InputEventKind kind) noexcept {
    switch (kind) {
        case InputEventKind::Key: return "key";
        case InputEventKind::Motion: return "motion";
        case InputEventKind::Focus: return "focus";
        case InputEventKind::Capture: return "capture";
        case InputEventKind::Drag: return "drag";
        case InputEventKind::TouchMode: return "touch_mode";
    }
    return "unknown";
}

InputChannel::~InputChannel() noexcept { reset(); }

InputChannel::InputChannel(InputChannel&& other) noexcept {
    *this = std::move(other);
}

InputChannel& InputChannel::operator=(InputChannel&& other) noexcept {
    if (this != &other) {
        reset();
        fd_ = std::exchange(other.fd_, -1);
        token_ = std::exchange(other.token_, nullptr);
        name_ = std::move(other.name_);
        pending_ack_ = std::exchange(other.pending_ack_, std::nullopt);
    }
    return *this;
}

void InputChannel::reset() noexcept {
    if (auto fd = std::exchange(fd_, -1); fd >= 0) close(fd);
#if defined(__ANDROID__)
    if (auto* token = std::exchange(token_, nullptr)) AIBinder_decStrong(token);
#endif
    token_ = nullptr;
    name_.clear();
    pending_ack_.reset();
}

InputResult<void> InputChannel::adopt_socket(int owned_fd, std::string name) noexcept {
    if (owned_fd < 0) return fail(InputErrorCode::invalid_channel(), "InputChannel FD is negative");
    int type = 0;
    socklen_t type_size = sizeof(type);
    sockaddr_storage address{};
    socklen_t address_size = sizeof(address);
    if (getsockopt(owned_fd, SOL_SOCKET, SO_TYPE, &type, &type_size) != 0 ||
        getsockname(owned_fd, reinterpret_cast<sockaddr*>(&address), &address_size) != 0) {
        const int status = errno;
        close(owned_fd);
        return fail(InputErrorCode::socket_failure(), "inspecting InputChannel socket", status);
    }
    if (type != SOCK_SEQPACKET || address.ss_family != AF_UNIX) {
        close(owned_fd);
        return fail(InputErrorCode::invalid_channel(), "InputChannel requires AF_UNIX/SOCK_SEQPACKET");
    }
    const int flags = fcntl(owned_fd, F_GETFL);
    const int descriptor_flags = fcntl(owned_fd, F_GETFD);
    if (flags < 0 || descriptor_flags < 0 ||
        fcntl(owned_fd, F_SETFL, flags | O_NONBLOCK) != 0 ||
        fcntl(owned_fd, F_SETFD, descriptor_flags | FD_CLOEXEC) != 0) {
        const int status = errno;
        close(owned_fd);
        return fail(InputErrorCode::socket_failure(), "configuring InputChannel socket", status);
    }
    reset();
    fd_ = owned_fd;
    name_ = std::move(name);
    return {};
}

InputResult<void> InputChannel::read_from_parcel(const AParcel* parcel) noexcept {
#if defined(__ANDROID__)
    // InputChannel JNI envelope + size-framed InputChannelCore, pinned alongside
    // the socket sources. Only public NDK functions interpret Parcel contents.
    if (parcel == nullptr) return fail(InputErrorCode::parcel_failure(), "null InputChannel Parcel");
    struct ReadGuard {
        const AParcel* parcel;
        std::int32_t position;
        int fd = -1;
        AIBinder* binder = nullptr;
        bool committed = false;
        ~ReadGuard() noexcept {
            if (fd >= 0) close(fd);
            if (binder != nullptr) AIBinder_decStrong(binder);
            if (!committed) (void)AParcel_setDataPosition(parcel, position);
        }
    } guard{parcel, AParcel_getDataPosition(parcel)};
    const auto parcel_error = [](const backend::ndk::os::ParcelError& error) noexcept {
        return fail(InputErrorCode::parcel_failure(), std::string(error.message()), error.native_status);
    };
    backend::ndk::os::ParcelReader reader(parcel);
    const auto initialized = reader.read_i32();
    if (!initialized) return parcel_error(initialized.error());
    if (*initialized != 1) return fail(InputErrorCode::parcel_failure(), "InputChannel initialized marker is not one");
    const auto core_start = reader.position();
    const auto bytes = reader.read_i32();
    if (!bytes) return parcel_error(bytes.error());
    if (*bytes < 4 || *bytes % 4 != 0 || *bytes > reader.size() - core_start) {
        return fail(InputErrorCode::parcel_failure(), "invalid size-framed InputChannelCore");
    }
    const auto core_end = core_start + *bytes;
    auto bounded = reader.bounded(core_end);
    if (!bounded) return parcel_error(bounded.error());
    auto channel_name = bounded->read_string(8191);
    if (!channel_name) return parcel_error(channel_name.error());
    if (!*channel_name || reader.position() >= core_end) {
        return fail(InputErrorCode::parcel_failure(), "InputChannelCore name or descriptor is missing");
    }
    auto status = AParcel_readParcelFileDescriptor(parcel, &guard.fd);
    if (status != STATUS_OK) return fail(InputErrorCode::parcel_failure(), "reading InputChannel PFD", status);
    if (guard.fd < 0 || reader.position() >= core_end) {
        return fail(InputErrorCode::parcel_failure(), "InputChannelCore descriptor or token is missing");
    }
    status = AParcel_readStrongBinder(parcel, &guard.binder);
    if (status != STATUS_OK) return fail(InputErrorCode::parcel_failure(), "reading InputChannel Binder", status);
    if (guard.binder == nullptr || reader.position() != core_end) {
        return fail(InputErrorCode::parcel_failure(), "InputChannelCore token/layout does not match pinned protocol");
    }
    auto result = adopt_socket(std::exchange(guard.fd, -1), std::move(**channel_name));
    if (!result) return result;
    token_ = std::exchange(guard.binder, nullptr);
    guard.committed = true;
    return {};
#else
    (void)parcel;
    return fail(InputErrorCode::parcel_failure(), "InputChannel Parcel decoding requires Android's NDK Binder runtime");
#endif
}

InputResult<void> InputChannel::flush_acknowledgement() noexcept {
    if (!pending_ack_) return {};
    ssize_t sent;
    do {
        sent = send(fd_, pending_ack_->data(), pending_ack_->size(), MSG_DONTWAIT | MSG_NOSIGNAL);
    } while (sent < 0 && errno == EINTR);
    if (sent < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return {};
        return fail(InputErrorCode::socket_failure(), "sending input FINISHED acknowledgement", errno);
    }
    if (sent != static_cast<ssize_t>(pending_ack_->size())) {
        return fail(InputErrorCode::socket_failure(), "short SOCK_SEQPACKET input acknowledgement");
    }
    pending_ack_.reset();
    return {};
}

InputResult<void> InputChannel::drain_events(const Callback& callback) noexcept {
    if (fd_ < 0) return fail(InputErrorCode::invalid_channel(), "cannot drain an unopened InputChannel");
    if (auto result = flush_acknowledgement(); !result) return result;
    if (pending_ack_) return {};
    for (std::size_t processed = 0; processed < kDrainBudget; ++processed) {
        std::array<std::uint8_t, kMaxPacketSize> packet{};
        iovec vector{packet.data(), packet.size()};
        msghdr message{};
        message.msg_iov = &vector;
        message.msg_iovlen = 1;
        ssize_t received;
        do {
            received = recvmsg(fd_, &message, MSG_DONTWAIT | MSG_TRUNC);
        } while (received < 0 && errno == EINTR);
        if (received < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) return {};
            return fail(InputErrorCode::socket_failure(), "receiving InputTransport message", errno);
        }
        if (received == 0) return fail(InputErrorCode::peer_closed(), "InputChannel peer closed the socket");
        if ((message.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) != 0 ||
            static_cast<std::size_t>(received) > packet.size()) {
            return malformed("oversized InputTransport packet or unexpected ancillary data");
        }
        const auto consume_time = monotonic_time();
        if (!consume_time) return std::unexpected(consume_time.error());
        auto event = decode_input_packet({packet.data(), static_cast<std::size_t>(received)});
        if (!event) return std::unexpected(event.error());
        event->consume_time_ns = *consume_time;
        const InputResult<bool> handled = callback ? callback(*event) : InputResult<bool>(false);
        pending_ack_.emplace();
        store32(pending_ack_->data(), static_cast<std::uint32_t>(WireType::Finished));
        store32(pending_ack_->data() + 4, event->seq);
        (*pending_ack_)[8] = handled && *handled ? 1 : 0;
        store64(pending_ack_->data() + 16, static_cast<std::uint64_t>(event->consume_time_ns));
        if (auto result = flush_acknowledgement(); !result) return result;
        if (!handled) return std::unexpected(handled.error());
        if (pending_ack_) return {};
    }
    return {};
}

bool InputChannel::readFromParcel(const AParcel* parcel, std::string* error) noexcept {
    return compatible(read_from_parcel(parcel), error);
}

bool InputChannel::adoptSocket(int fd, std::string name, std::string* error) noexcept {
    return compatible(adopt_socket(fd, std::move(name)), error);
}

bool InputChannel::drain(const Callback& callback, std::string* error) noexcept {
    return compatible(drain_events(callback), error);
}

} // namespace backend::android17::view::detail
