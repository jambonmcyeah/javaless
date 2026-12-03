#include "backend/android17/view/runtime/input_channel.hpp"

#if defined(__ANDROID__)
#include "backend/android17/os/parcel/parcel_reader.hpp"
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#endif

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <exception>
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

bool Fail(std::string* error, const std::string& message) {
    if (error != nullptr) *error = message;
    return false;
}

uint32_t Load32(const uint8_t* data) {
    return static_cast<uint32_t>(data[0]) |
           (static_cast<uint32_t>(data[1]) << 8) |
           (static_cast<uint32_t>(data[2]) << 16) |
           (static_cast<uint32_t>(data[3]) << 24);
}

uint64_t Load64(const uint8_t* data) {
    return static_cast<uint64_t>(Load32(data)) |
           (static_cast<uint64_t>(Load32(data + 4)) << 32);
}

int32_t LoadSigned32(const uint8_t* data) {
    const uint32_t bits = Load32(data);
    int32_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

int64_t LoadSigned64(const uint8_t* data) {
    const uint64_t bits = Load64(data);
    int64_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

float LoadFloat(const uint8_t* data) {
    static_assert(sizeof(float) == 4, "InputTransport requires 32-bit floats");
    const uint32_t bits = Load32(data);
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

void Store32(uint8_t* data, uint32_t value) {
    for (unsigned int i = 0; i < 4; ++i) data[i] = static_cast<uint8_t>(value >> (8 * i));
}

void Store64(uint8_t* data, uint64_t value) {
    for (unsigned int i = 0; i < 8; ++i) data[i] = static_cast<uint8_t>(value >> (8 * i));
}

unsigned int CountBits(uint64_t bits) {
    unsigned int count = 0;
    while (bits != 0) {
        bits &= bits - 1;
        ++count;
    }
    return count;
}

bool SizeIs(std::size_t actual, std::size_t expected, std::string* error) {
    if (actual == expected) return true;
    return Fail(error, "InputTransport packet size " + std::to_string(actual) +
                       " does not match expected " + std::to_string(expected));
}

bool DecodePacket(const uint8_t* packet, std::size_t size, InputEvent* event, std::string* error) {
    if (size < kHeaderSize) return Fail(error, "truncated InputTransport header");
    const uint32_t type_value = Load32(packet);
    event->seq = Load32(packet + 4);
    if (event->seq == 0) return Fail(error, "InputTransport event has reserved sequence zero");
    const uint8_t* body = packet + kHeaderSize;
    const auto type = static_cast<WireType>(type_value);
    switch (type) {
        case WireType::Key:
            if (!SizeIs(size, kHeaderSize + 96, error)) return false;
            event->kind = InputEventKind::Key;
            event->event_id = LoadSigned32(body);
            event->event_time_ns = LoadSigned64(body + 8);
            event->action = LoadSigned32(body + 60);
            event->flags = LoadSigned32(body + 64);
            event->key_code = LoadSigned32(body + 68);
            event->repeat_count = LoadSigned32(body + 80);
            return true;
        case WireType::Motion: {
            if (size < kHeaderSize + kMotionPrefixSize) {
                return Fail(error, "truncated InputTransport motion prefix");
            }
            const uint32_t count = Load32(body + 4);
            if (count == 0 || count > kMaxPointers) {
                return Fail(error, "InputTransport pointer count is outside 1..16");
            }
            if (!SizeIs(size, kHeaderSize + kMotionPrefixSize + count * kMotionPointerSize, error)) {
                return false;
            }
            event->kind = InputEventKind::Motion;
            event->event_id = LoadSigned32(body);
            event->event_time_ns = LoadSigned64(body + 8);
            event->action = LoadSigned32(body + 60);
            event->flags = LoadSigned32(body + 68);
            event->pointer_count = count;
            const uint32_t action = static_cast<uint32_t>(event->action) & 0xff;
            const uint32_t action_pointer = (static_cast<uint32_t>(event->action) >> 8) & 0xff;
            if ((action == 5 || action == 6) && action_pointer >= count) {
                return Fail(error, "motion pointer action index exceeds pointer count");
            }
            uint32_t pointer_ids = 0;
            for (uint32_t i = 0; i < count; ++i) {
                const uint8_t* pointer = body + kMotionPrefixSize + i * kMotionPointerSize;
                const int32_t id = LoadSigned32(pointer);
                if (id < 0 || id > 31 || (pointer_ids & (uint32_t{1} << id)) != 0) {
                    return Fail(error, "invalid or duplicate motion pointer ID");
                }
                pointer_ids |= uint32_t{1} << id;
                if (CountBits(Load64(pointer + 8)) > kMaxAxes || pointer[136] > 1) {
                    return Fail(error, "invalid motion axis count or resampled boolean");
                }
            }
            const uint8_t* first = body + kMotionPrefixSize;
            const uint64_t axes = Load64(first + 8);
            // Android BitSet64 numbers axis zero from the most-significant bit.
            const bool has_x = (axes & (uint64_t{1} << 63)) != 0;
            const bool has_y = (axes & (uint64_t{1} << 62)) != 0;
            const float x = has_x ? LoadFloat(first + 16) : 0;
            const float y = has_y ? LoadFloat(first + 16 + (has_x ? 4 : 0)) : 0;
            // Match the serialized ui::Transform getters: x' = dsdx*x +
            // dtdx*y + tx, y' = dtdy*x + dsdy*y + ty. Transform::set() uses
            // differently ordered parameter names; do not infer this from them.
            event->x = LoadFloat(body + 96) * x + LoadFloat(body + 100) * y + LoadFloat(body + 112);
            event->y = LoadFloat(body + 104) * x + LoadFloat(body + 108) * y + LoadFloat(body + 116);
            return true;
        }
        case WireType::Focus:
        case WireType::Capture:
        case WireType::TouchMode:
            if (!SizeIs(size, kHeaderSize + 8, error)) return false;
            if (body[4] > 1) return Fail(error, "invalid InputTransport state boolean");
            event->kind = type == WireType::Focus ? InputEventKind::Focus :
                          type == WireType::Capture ? InputEventKind::Capture :
                                                     InputEventKind::TouchMode;
            event->event_id = LoadSigned32(body);
            event->enabled = body[4] != 0;
            return true;
        case WireType::Drag:
            if (!SizeIs(size, kHeaderSize + 16, error)) return false;
            if (body[12] > 1) return Fail(error, "invalid InputTransport drag boolean");
            event->kind = InputEventKind::Drag;
            event->event_id = LoadSigned32(body);
            event->x = LoadFloat(body + 4);
            event->y = LoadFloat(body + 8);
            event->enabled = body[12] != 0;
            return true;
        case WireType::Finished:
        case WireType::Timeline:
            return Fail(error, "received publisher-side FINISHED/TIMELINE on the consumer input socket");
    }
    return Fail(error, "unsupported InputTransport message type " + std::to_string(type_value));
}

bool MonotonicTime(int64_t* nanoseconds, std::string* error) {
    timespec time {};
    if (clock_gettime(CLOCK_MONOTONIC, &time) != 0) {
        return Fail(error, std::string("clock_gettime for input consume time: ") + std::strerror(errno));
    }
    *nanoseconds = static_cast<int64_t>(time.tv_sec) * 1000000000LL + time.tv_nsec;
    return true;
}

}  // namespace

const char* inputEventName(InputEventKind kind) {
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

InputChannel::~InputChannel() { reset(); }

InputChannel::InputChannel(InputChannel&& other) noexcept {
    *this = std::move(other);
}

InputChannel& InputChannel::operator=(InputChannel&& other) noexcept {
    if (this != &other) {
        reset();
        fd_ = std::exchange(other.fd_, -1);
        token_ = std::exchange(other.token_, nullptr);
        name_ = std::move(other.name_);
        pending_acks_ = std::move(other.pending_acks_);
        other.pending_acks_.clear();
    }
    return *this;
}

void InputChannel::reset() {
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
#if defined(__ANDROID__)
    if (token_ != nullptr) AIBinder_decStrong(token_);
#endif
    token_ = nullptr;
    name_.clear();
    pending_acks_.clear();
}

bool InputChannel::adoptSocket(int owned_fd, std::string name, std::string* error) {
    if (owned_fd < 0) return Fail(error, "InputChannel socket FD is negative");
    int type = 0;
    socklen_t type_size = sizeof(type);
    sockaddr_storage address {};
    socklen_t address_size = sizeof(address);
    if (getsockopt(owned_fd, SOL_SOCKET, SO_TYPE, &type, &type_size) != 0 ||
        type != SOCK_SEQPACKET || getsockname(owned_fd, reinterpret_cast<sockaddr*>(&address),
                                            &address_size) != 0 || address.ss_family != AF_UNIX) {
        close(owned_fd);
        return Fail(error, "InputChannel requires an AF_UNIX/SOCK_SEQPACKET socket");
    }
    const int flags = fcntl(owned_fd, F_GETFL);
    const int descriptor_flags = fcntl(owned_fd, F_GETFD);
    if (flags < 0 || descriptor_flags < 0 ||
        fcntl(owned_fd, F_SETFL, flags | O_NONBLOCK) != 0 ||
        fcntl(owned_fd, F_SETFD, descriptor_flags | FD_CLOEXEC) != 0) {
        const int saved_errno = errno;
        close(owned_fd);
        return Fail(error, std::string("configuring InputChannel socket: ") + std::strerror(saved_errno));
    }
    reset();
    fd_ = owned_fd;
    name_ = std::move(name);
    return true;
}

bool InputChannel::readFromParcel(const AParcel* parcel, std::string* error) {
#if defined(__ANDROID__)
    // InputChannel JNI envelope is in frameworks/base/core/jni/android_view_InputChannel.cpp.
    // Core fields are declared in frameworks/native/libs/input/android/os/InputChannelCore.aidl:
    //   @utf8InCpp String name; ParcelFileDescriptor fd; IBinder token;
    // Both are pinned to android-17.0.0_r1. AParcel's public PFD reader returns
    // a duplicated, caller-owned FD, including the PFD's own presence/envelope.
    if (parcel == nullptr) return Fail(error, "null InputChannel Parcel");
    const int32_t initial_position = AParcel_getDataPosition(parcel);
    int owned_fd = -1;
    try {
        backend::android17::os::detail::ParcelReader reader(parcel);
        if (!reader.boolean()) reader.fail("InputChannel is not initialized");
        const int32_t core_start = reader.position();
        const int32_t bytes = reader.i32();
        if (bytes < 4 || bytes % 4 != 0 || bytes > reader.size() - core_start) {
            reader.fail("invalid size-framed InputChannelCore");
        }
        const int32_t core_end = core_start + bytes;
        const std::string channel_name = reader.string16();
        if (reader.position() >= core_end) reader.fail("InputChannelCore has no descriptor");
        reader.check(AParcel_readParcelFileDescriptor(parcel, &owned_fd), "read InputChannel PFD");
        if (owned_fd < 0 || reader.position() >= core_end) {
            reader.fail("InputChannelCore descriptor or token is missing");
        }
        ::ndk::SpAIBinder connection_token = reader.binder(true);
        if (reader.position() != core_end) {
            reader.fail("InputChannelCore fields do not exactly consume the pinned layout");
        }
        const int transferred_fd = std::exchange(owned_fd, -1);
        if (!adoptSocket(transferred_fd, channel_name, error)) {
            (void)AParcel_setDataPosition(parcel, initial_position);
            return false;
        }
        AIBinder_incStrong(connection_token.get());
        token_ = connection_token.get();
        return true;
    } catch (const std::exception& exception) {
        if (owned_fd >= 0) close(owned_fd);
        (void)AParcel_setDataPosition(parcel, initial_position);
        return Fail(error, exception.what());
    }
#else
    (void)parcel;
    return Fail(error, "InputChannel Parcel decoding requires Android's NDK Binder runtime");
#endif
}

bool InputChannel::flushAcknowledgements(std::string* error) {
    while (!pending_acks_.empty()) {
        const auto& packet = pending_acks_.front();
        ssize_t sent;
        do {
            sent = send(fd_, packet.data(), packet.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
        } while (sent < 0 && errno == EINTR);
        if (sent < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) return true;
            return Fail(error, std::string("sending input FINISHED acknowledgement: ") + std::strerror(errno));
        }
        if (sent != static_cast<ssize_t>(packet.size())) {
            return Fail(error, "short write of a SOCK_SEQPACKET input acknowledgement");
        }
        pending_acks_.pop_front();
    }
    return true;
}

bool InputChannel::drain(const Callback& callback, std::string* error) {
    if (fd_ < 0) return Fail(error, "cannot drain an unopened InputChannel");
    if (!flushAcknowledgements(error)) return false;
    if (!pending_acks_.empty()) return true;
    for (std::size_t processed = 0; processed < kDrainBudget; ++processed) {
        std::array<uint8_t, kMaxPacketSize> packet{};
        iovec vector {packet.data(), packet.size()};
        msghdr message {};
        message.msg_iov = &vector;
        message.msg_iovlen = 1;
        ssize_t received;
        do {
            received = recvmsg(fd_, &message, MSG_DONTWAIT | MSG_TRUNC);
        } while (received < 0 && errno == EINTR);
        if (received < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) return true;
            return Fail(error, std::string("receiving InputTransport message: ") + std::strerror(errno));
        }
        if (received == 0) return Fail(error, "InputChannel peer closed the socket");
        if ((message.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) != 0 ||
            static_cast<std::size_t>(received) > packet.size()) {
            return Fail(error, "oversized InputTransport packet or unexpected ancillary data");
        }
        InputEvent event;
        if (!MonotonicTime(&event.consume_time_ns, error) ||
            !DecodePacket(packet.data(), static_cast<std::size_t>(received), &event, error)) {
            return false;
        }
        bool handled = false;
        std::string callback_error;
        try {
            handled = callback ? callback(event) : false;
        } catch (const std::exception& exception) {
            callback_error = std::string("input callback failed: ") + exception.what();
        } catch (...) {
            callback_error = "input callback failed with an unknown exception";
        }
        std::array<uint8_t, 24> acknowledgement{};
        Store32(acknowledgement.data(), static_cast<uint32_t>(WireType::Finished));
        Store32(acknowledgement.data() + 4, event.seq);
        acknowledgement[8] = handled ? 1 : 0;
        Store64(acknowledgement.data() + 16, static_cast<uint64_t>(event.consume_time_ns));
        pending_acks_.push_back(acknowledgement);
        if (!flushAcknowledgements(error)) return false;
        if (!callback_error.empty()) return Fail(error, callback_error);
        if (!pending_acks_.empty()) return true;
    }
    return true;
}

}  // namespace backend::android17::view::detail
