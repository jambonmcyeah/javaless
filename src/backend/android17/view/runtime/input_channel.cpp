#include <backend/android17/view/input_channel.hpp>

#if defined(__ANDROID__)
#include <backend/ndk/os/parcel.hpp>
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#endif

#include <array>
#include <cerrno>
#include <new>
#include <cstddef>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <utility>

namespace backend::android17::view {
namespace {

using InputError = InputChannel::Error;
using InputErrorCode = InputChannel::Status;
template<class T> using InputResult = std::expected<T, InputError>;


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

std::expected<InputChannel::Event, InputChannel::Error> InputChannel::decode_packet(std::span<const uint8_t> bytes) noexcept {
    const auto* packet = bytes.data();
    const auto size = bytes.size();
    Event event;
    if (size < kHeaderSize) return malformed("truncated InputTransport header");
    const uint32_t type_value = load32(packet);
    event.seq = load32(packet + 4);
    if (event.seq == 0) return malformed("InputTransport event has reserved sequence zero");
    const uint8_t* body = packet + kHeaderSize;
    const auto type = static_cast<WireType>(type_value);
    switch (type) {
        case WireType::Key:
            if (auto result = size_is(size, kHeaderSize + 96); !result) return std::unexpected(result.error());
            event.kind = Kind::key();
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
            event.kind = Kind::motion();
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
            event.kind = type == WireType::Focus ? Kind::focus() :
                          type == WireType::Capture ? Kind::capture() :
                                                     Kind::touch_mode();
            event.event_id = load_signed32(body);
            event.enabled = body[4] != 0;
            return event;
        case WireType::Drag:
            if (auto result = size_is(size, kHeaderSize + 16); !result) return std::unexpected(result.error());
            if (body[12] > 1) return malformed("invalid InputTransport drag boolean");
            event.kind = Kind::drag();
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

struct InputChannel::State {
    struct Delivery {
        std::uint32_t sequence;
        std::int64_t consume_time_ns;
    };
    int descriptor = -1;
    AIBinder* token = nullptr;
    std::string name;
    std::optional<std::array<std::uint8_t, 24>> pending_ack;
    std::optional<Delivery> delivery;

    ~State() noexcept {
        if (descriptor >= 0) close(descriptor);
#if defined(__ANDROID__)
        if (token != nullptr) AIBinder_decStrong(token);
#endif
    }
};

bool InputChannel::valid() const noexcept { return state_ != nullptr; }
int InputChannel::descriptor() const noexcept { return state_ ? state_->descriptor : -1; }
std::string_view InputChannel::name() const noexcept { return state_ ? std::string_view(state_->name) : std::string_view{}; }
AIBinder* InputChannel::token() const noexcept { return state_ ? state_->token : nullptr; }
void InputChannel::release() noexcept { delete std::exchange(state_, nullptr); }
bool InputChannel::pending_acknowledgement() const noexcept { return state_ && state_->pending_ack.has_value(); }

std::expected<core::owned<InputChannel>, InputChannel::Error> InputChannel::adopt_socket(
        int owned_fd, std::string name) noexcept {
    if (owned_fd < 0) return fail(Status::invalid_argument(), "InputChannel FD is negative");
    struct DescriptorGuard {
        int fd;
        ~DescriptorGuard() noexcept { if (fd >= 0) close(fd); }
    } guard{owned_fd};
    int type = 0;
    socklen_t type_size = sizeof(type);
    sockaddr_storage address{};
    socklen_t address_size = sizeof(address);
    if (getsockopt(owned_fd, SOL_SOCKET, SO_TYPE, &type, &type_size) != 0 ||
        getsockname(owned_fd, reinterpret_cast<sockaddr*>(&address), &address_size) != 0) {
        return fail(Status::socket_failure(), "inspecting InputChannel socket", errno);
    }
    if (type != SOCK_SEQPACKET || address.ss_family != AF_UNIX) {
        return fail(Status::invalid_argument(), "InputChannel requires AF_UNIX/SOCK_SEQPACKET");
    }
    const int flags = fcntl(owned_fd, F_GETFL);
    if (flags < 0 || fcntl(owned_fd, F_SETFL, flags | O_NONBLOCK) != 0) {
        return fail(Status::socket_failure(), "configuring InputChannel socket flags", errno);
    }
    const int descriptor_flags = fcntl(owned_fd, F_GETFD);
    if (descriptor_flags < 0 || fcntl(owned_fd, F_SETFD, descriptor_flags | FD_CLOEXEC) != 0) {
        return fail(Status::socket_failure(), "configuring InputChannel socket", errno);
    }
    auto* state = new (std::nothrow) State{owned_fd, nullptr, std::move(name), std::nullopt, std::nullopt};
    if (!state) return fail(Status::allocation_failure(), "allocating InputChannel state", ENOMEM);
    guard.fd = -1;
    return core::owned<InputChannel>::adopt(InputChannel{state});
}

std::expected<core::owned<InputChannel>, InputChannel::Error> InputChannel::from_parcel(const AParcel* parcel) noexcept {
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
    result->get().state_->token = std::exchange(guard.binder, nullptr);
    guard.committed = true;
    return result;
#else
    (void)parcel;
    return fail(InputErrorCode::parcel_failure(), "InputChannel Parcel decoding requires Android's NDK Binder runtime");
#endif
}

std::expected<bool, InputChannel::Error> InputChannel::flush_acknowledgement() const noexcept {
    if (!state_) return fail(Status::invalid_state(), "InputChannel is empty");
    if (!state_->pending_ack) return true;
    ssize_t sent;
    do {
        sent = send(state_->descriptor, state_->pending_ack->data(), state_->pending_ack->size(),
                    MSG_DONTWAIT | MSG_NOSIGNAL);
    } while (sent < 0 && errno == EINTR);
    if (sent < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return false;
        return fail(Status::socket_failure(), "sending input FINISHED acknowledgement", errno);
    }
    if (sent != static_cast<ssize_t>(state_->pending_ack->size())) {
        return fail(Status::socket_failure(), "short SOCK_SEQPACKET input acknowledgement");
    }
    state_->pending_ack.reset();
    return true;
}

std::expected<void, InputChannel::Error> InputChannel::acknowledge(const Event& event, bool handled) const noexcept {
    if (!state_ || state_->pending_ack || !state_->delivery) {
        return fail(Status::invalid_state(), "InputChannel has no delivery available to acknowledge");
    }
    if (event.seq != state_->delivery->sequence || event.consume_time_ns != state_->delivery->consume_time_ns) {
        return fail(Status::invalid_argument(), "Acknowledgement does not match the outstanding input delivery");
    }
    state_->pending_ack.emplace();
    store32(state_->pending_ack->data(), static_cast<std::uint32_t>(WireType::Finished));
    store32(state_->pending_ack->data() + 4, state_->delivery->sequence);
    (*state_->pending_ack)[8] = handled ? 1 : 0;
    store64(state_->pending_ack->data() + 16, static_cast<std::uint64_t>(state_->delivery->consume_time_ns));
    state_->delivery.reset();
    auto result = flush_acknowledgement();
    if (!result) return std::unexpected(std::move(result.error()));
    return {};
}

std::expected<std::optional<InputChannel::Event>, InputChannel::Error> InputChannel::receive() const noexcept {
    if (!state_ || state_->pending_ack || state_->delivery) {
        return fail(Status::invalid_state(), "InputChannel is empty or has an unacknowledged delivery");
    }
    std::array<std::uint8_t, kMaxPacketSize> packet{};
    iovec vector{packet.data(), packet.size()};
    msghdr message{};
    message.msg_iov = &vector;
    message.msg_iovlen = 1;
    ssize_t received;
    do { received = recvmsg(state_->descriptor, &message, MSG_DONTWAIT | MSG_TRUNC); }
    while (received < 0 && errno == EINTR);
    if (received < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return std::optional<Event>{};
        return fail(Status::socket_failure(), "receiving InputTransport message", errno);
    }
    if (received == 0) return fail(Status::peer_closed(), "InputChannel peer closed the socket");
    if ((message.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) != 0 ||
            static_cast<std::size_t>(received) > packet.size()) {
        return malformed("oversized InputTransport packet or unexpected ancillary data");
    }
    auto consume_time = monotonic_time();
    if (!consume_time) return std::unexpected(std::move(consume_time.error()));
    auto event = decode_packet({packet.data(), static_cast<std::size_t>(received)});
    if (!event) return std::unexpected(std::move(event.error()));
    event->consume_time_ns = *consume_time;
    state_->delivery = State::Delivery{event->seq, event->consume_time_ns};
    return std::optional<Event>{std::move(*event)};
}

} // namespace backend::android17::view
