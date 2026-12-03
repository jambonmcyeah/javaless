#include "runtime/input_channel.h"

#if defined(__ANDROID__)
#include <javaless/backend/ndk/parcel.hpp>
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#endif

#include <bit>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <utility>

namespace execapp {
namespace {

// Private Android 17 protocol. See protocol/input-sources/sources.lock.json:
// InputTransport.h, Input.h and StructLayout_test.cpp define these offsets;
// Input.cpp defines source-dependent coordinate/angle transformation rules.
constexpr std::size_t header_size = 8;
constexpr std::size_t motion_prefix_size = 160;
constexpr std::size_t motion_pointer_size = 144;
constexpr std::uint32_t max_pointers = 16;
constexpr std::uint32_t max_packed_axes = 30;
constexpr std::size_t max_packet_size = 2472;
constexpr std::size_t drain_budget = 256;
static_assert(max_pointers <= jl::view::max_motion_pointers);

enum class WireType : std::uint32_t {
    key, motion, finished, focus, capture, drag, timeline, touch_mode,
};

[[nodiscard]] std::unexpected<InputError> fail(InputErrorCode code, std::string detail,
                                               int native_status = 0) noexcept {
    return std::unexpected(InputError{code, native_status, std::move(detail)});
}

[[nodiscard]] std::unexpected<InputError> malformed(std::string detail) noexcept {
    return fail(InputErrorCode::malformed_packet(), std::move(detail));
}

[[nodiscard]] std::uint32_t load32(const std::uint8_t* data) noexcept {
    return static_cast<std::uint32_t>(data[0]) |
           (static_cast<std::uint32_t>(data[1]) << 8) |
           (static_cast<std::uint32_t>(data[2]) << 16) |
           (static_cast<std::uint32_t>(data[3]) << 24);
}

[[nodiscard]] std::uint64_t load64(const std::uint8_t* data) noexcept {
    return static_cast<std::uint64_t>(load32(data)) |
           (static_cast<std::uint64_t>(load32(data + 4)) << 32);
}

[[nodiscard]] std::int32_t signed32(const std::uint8_t* data) noexcept {
    return std::bit_cast<std::int32_t>(load32(data));
}

[[nodiscard]] std::int64_t signed64(const std::uint8_t* data) noexcept {
    return std::bit_cast<std::int64_t>(load64(data));
}

[[nodiscard]] float load_float(const std::uint8_t* data) noexcept {
    static_assert(sizeof(float) == 4);
    return std::bit_cast<float>(load32(data));
}

void store32(std::uint8_t* data, std::uint32_t value) noexcept {
    for (unsigned i = 0; i < 4; ++i) data[i] = static_cast<std::uint8_t>(value >> (8 * i));
}

void store64(std::uint8_t* data, std::uint64_t value) noexcept {
    for (unsigned i = 0; i < 8; ++i) data[i] = static_cast<std::uint8_t>(value >> (8 * i));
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

[[nodiscard]] jl::view::ToolType tool_type(std::int32_t value) noexcept {
    using jl::view::ToolType;
    switch (value) {
        case 1: return ToolType::finger();
        case 2: return ToolType::stylus();
        case 3: return ToolType::mouse();
        case 4: return ToolType::eraser();
        case 5: return ToolType::palm();
        default: return ToolType::unknown();
    }
}

struct Point { float x; float y; };

struct Transform {
    float xx;
    float xy;
    float yx;
    float yy;
    float tx;
    float ty;

    [[nodiscard]] Point apply(float x, float y) const noexcept {
        return {xx * x + xy * y + tx, yx * x + yy * y + ty};
    }
};

[[nodiscard]] Transform load_transform(const std::uint8_t* data) noexcept {
    return {load_float(data), load_float(data + 4), load_float(data + 8),
            load_float(data + 12), load_float(data + 16), load_float(data + 20)};
}

[[nodiscard]] float rounded(float value) noexcept {
    return std::round(value * 1024.0F) / 1024.0F;
}

[[nodiscard]] Point transform_point(const Transform& transform, float x, float y,
                                    bool offset) noexcept {
    auto point = transform.apply(x, y);
    // Preserve AOSP's evaluation order, including floating-point subtraction
    // of the transformed origin, before rounding to 1/1024 units.
    if (!offset) {
        const auto origin = transform.apply(0, 0);
        point.x -= origin.x;
        point.y -= origin.y;
    }
    return {rounded(point.x), rounded(point.y)};
}

[[nodiscard]] jl::view::MotionCoordinates coordinates(const jl::view::AxisValues& axes,
        const Transform& transform, std::uint32_t source, std::int32_t flags) noexcept {
    jl::view::MotionCoordinates result{axes.value(0), axes.value(1), axes.value(27),
                                      axes.value(28), axes.value(8)};
    // SOURCE_CLASS_JOYSTICK, SOURCE_CLASS_POSITION and SOURCE_MOUSE_RELATIVE.
    if ((source & 0x10U) != 0 || (source & 0x08U) != 0 ||
        (source & 0x00020004U) == 0x00020004U) return result;

    const auto xy = transform_point(transform, result.x, result.y, (source & 0x02U) != 0);
    const auto relative = transform_point(transform, result.relative_x, result.relative_y, false);
    result.x = xy.x;
    result.y = xy.y;
    result.relative_x = relative.x;
    result.relative_y = relative.y;
    // Android 17 MotionEventFlag.aidl: orientation is meaningful only when
    // SUPPORTS_ORIENTATION is set. Directional tools retain the full pi range.
    if ((flags & 0x80) == 0) {
        result.orientation = 0;
    } else {
        auto direction = transform.apply(std::sin(result.orientation), -std::cos(result.orientation));
        const auto origin = transform.apply(0, 0);
        direction.x -= origin.x;
        direction.y -= origin.y;
        if ((flags & 0x100) == 0 && direction.y > 0) {
            direction.x = -direction.x;
            direction.y = -direction.y;
        }
        result.orientation = std::atan2(direction.x, -direction.y);
    }
    return result;
}

[[nodiscard]] InputResult<std::int64_t> monotonic_time() noexcept {
    timespec time{};
    if (clock_gettime(CLOCK_MONOTONIC, &time) != 0) {
        return fail(InputErrorCode::clock_failure(), "clock_gettime for input consume time", errno);
    }
    return static_cast<std::int64_t>(time.tv_sec) * 1000000000LL + time.tv_nsec;
}

} // namespace

InputResult<InputEvent> decode_input_packet(std::span<const std::uint8_t> packet) noexcept {
    if (packet.size() < header_size) return malformed("truncated InputTransport header");
    InputEvent event;
    event.seq = load32(packet.data() + 4);
    if (event.seq == 0) return malformed("InputTransport event has reserved sequence zero");
    const auto* body = packet.data() + header_size;
    const auto type = static_cast<WireType>(load32(packet.data()));
    switch (type) {
        case WireType::key:
            if (packet.size() != header_size + 96) return malformed("incorrect InputTransport key size");
            event.kind = InputEventKind::Key;
            event.event_id = signed32(body);
            event.event_time_ns = signed64(body + 8);
            event.device_id = signed32(body + 16);
            event.source = load32(body + 20);
            event.display_id = signed32(body + 24);
            event.action = signed32(body + 60);
            event.flags = signed32(body + 64);
            event.key_code = signed32(body + 68);
            event.scan_code = signed32(body + 72);
            event.meta_state = signed32(body + 76);
            event.repeat_count = signed32(body + 80);
            event.down_time_ns = signed64(body + 88);
            return event;
        case WireType::motion: {
            if (packet.size() < header_size + motion_prefix_size) return malformed("truncated motion prefix");
            const auto count = load32(body + 4);
            if (count == 0 || count > max_pointers) return malformed("motion pointer count is outside 1..16");
            if (packet.size() != header_size + motion_prefix_size + count * motion_pointer_size) {
                return malformed("motion pointer count does not match packet size");
            }
            event.kind = InputEventKind::Motion;
            event.event_id = signed32(body);
            event.event_time_ns = signed64(body + 8);
            event.device_id = signed32(body + 16);
            event.source = load32(body + 20);
            event.display_id = signed32(body + 24);
            event.action = signed32(body + 60);
            event.action_button = signed32(body + 64);
            event.flags = signed32(body + 68);
            event.meta_state = signed32(body + 72);
            event.button_state = signed32(body + 76);
            event.classification = body[80];
            event.edge_flags = signed32(body + 84);
            event.down_time_ns = signed64(body + 88);
            event.x_precision = load_float(body + 120);
            event.y_precision = load_float(body + 124);
            event.pointer_count = count;
            const auto action = static_cast<std::uint32_t>(event.action) & 0xffU;
            event.action_index = (static_cast<std::uint32_t>(event.action) >> 8) & 0xffU;
            if ((action == 5 || action == 6) && event.action_index >= count) {
                return malformed("motion action pointer index exceeds pointer count");
            }
            const auto transform = load_transform(body + 96);
            const auto raw_transform = load_transform(body + 136);
            const auto cursor_x = load_float(body + 128);
            const auto cursor_y = load_float(body + 132);
            if (!std::isnan(cursor_x) && !std::isnan(cursor_y)) {
                const auto cursor = transform_point(transform, cursor_x, cursor_y, true);
                event.cursor_position = jl::view::MotionEvent::CursorPosition{cursor.x, cursor.y};
            }
            std::uint32_t pointer_ids = 0;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto* bytes = body + motion_prefix_size + i * motion_pointer_size;
                auto& pointer = event.pointers[i];
                pointer.id = signed32(bytes);
                if (pointer.id < 0 || pointer.id > 31 ||
                    (pointer_ids & (std::uint32_t{1} << pointer.id)) != 0) {
                    return malformed("invalid or duplicate motion pointer ID");
                }
                pointer_ids |= std::uint32_t{1} << pointer.id;
                pointer.native_tool_type = signed32(bytes + 4);
                pointer.tool_type = tool_type(pointer.native_tool_type);
                const auto bits = load64(bytes + 8);
                if (std::popcount(bits) > static_cast<int>(max_packed_axes) || bytes[136] > 1) {
                    return malformed("invalid motion axis count or resampled boolean");
                }
                pointer.resampled = bytes[136] != 0;
                std::size_t packed_index = 0;
                for (std::uint32_t axis = 0; axis < jl::view::max_motion_axes; ++axis) {
                    // Android BitSet64 numbers axis zero from the highest bit.
                    if ((bits & (std::uint64_t{1} << (63 - axis))) == 0) continue;
                    pointer.device_axes.present |= std::uint64_t{1} << axis;
                    pointer.device_axes.values[axis] = load_float(bytes + 16 + 4 * packed_index++);
                }
                pointer.coordinates = coordinates(pointer.device_axes, transform, event.source, event.flags);
                pointer.raw_coordinates = coordinates(pointer.device_axes, raw_transform, event.source, event.flags);
            }
            event.x = event.pointers[0].coordinates.x;
            event.y = event.pointers[0].coordinates.y;
            return event;
        }
        case WireType::focus:
        case WireType::capture:
        case WireType::touch_mode:
            if (packet.size() != header_size + 8) return malformed("incorrect input state packet size");
            if (body[4] > 1) return malformed("invalid InputTransport state boolean");
            event.kind = type == WireType::focus ? InputEventKind::Focus :
                         type == WireType::capture ? InputEventKind::Capture : InputEventKind::TouchMode;
            event.event_id = signed32(body);
            event.enabled = body[4] != 0;
            return event;
        case WireType::drag:
            if (packet.size() != header_size + 16) return malformed("incorrect drag packet size");
            if (body[12] > 1) return malformed("invalid InputTransport drag boolean");
            event.kind = InputEventKind::Drag;
            event.event_id = signed32(body);
            event.x = load_float(body + 4);
            event.y = load_float(body + 8);
            event.enabled = body[12] != 0;
            return event;
        case WireType::finished:
        case WireType::timeline:
            return fail(InputErrorCode::unsupported_message(), "publisher-side FINISHED/TIMELINE on consumer socket");
    }
    return fail(InputErrorCode::unsupported_message(), "unsupported InputTransport message type");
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
    const auto parcel_error = [](const jl::backend::ndk::ParcelError& error) noexcept {
        return fail(InputErrorCode::parcel_failure(), std::string(error.message()), error.native_status);
    };
    jl::backend::ndk::ParcelReader reader(parcel);
    const auto initialized = reader.read_bool();
    if (!initialized) return parcel_error(initialized.error());
    if (!*initialized) return fail(InputErrorCode::parcel_failure(), "InputChannel is not initialized");
    const auto core_start = reader.position();
    const auto bytes = reader.read_i32();
    if (!bytes) return parcel_error(bytes.error());
    if (*bytes < 4 || *bytes % 4 != 0 || *bytes > reader.size() - core_start) {
        return fail(InputErrorCode::parcel_failure(), "invalid size-framed InputChannelCore");
    }
    const auto core_end = core_start + *bytes;
    auto channel_name = reader.read_string(8191);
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
    for (std::size_t processed = 0; processed < drain_budget; ++processed) {
        std::array<std::uint8_t, max_packet_size> packet{};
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
        store32(pending_ack_->data(), static_cast<std::uint32_t>(WireType::finished));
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

} // namespace execapp
