#include "runtime/input_channel.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <cstdlib>
#include <limits>
#include <string>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

int failures = 0;
int checks = 0;

void Check(bool value, const char* description) noexcept {
    ++checks;
    if (!value) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", description);
    }
}

void Put32(std::vector<uint8_t>& packet, std::size_t offset, uint32_t value) noexcept {
    for (unsigned int i = 0; i < 4; ++i) packet[offset + i] = static_cast<uint8_t>(value >> (8 * i));
}

void Put64(std::vector<uint8_t>& packet, std::size_t offset, uint64_t value) noexcept {
    for (unsigned int i = 0; i < 8; ++i) packet[offset + i] = static_cast<uint8_t>(value >> (8 * i));
}

void PutFloat(std::vector<uint8_t>& packet, std::size_t offset, float value) noexcept {
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    Put32(packet, offset, bits);
}

uint32_t Get32(const uint8_t* bytes) noexcept {
    return static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8) |
           (static_cast<uint32_t>(bytes[2]) << 16) | (static_cast<uint32_t>(bytes[3]) << 24);
}

uint64_t Get64(const uint8_t* bytes) noexcept {
    return static_cast<uint64_t>(Get32(bytes)) | (static_cast<uint64_t>(Get32(bytes + 4)) << 32);
}

int64_t Now() noexcept {
    timespec value {};
    clock_gettime(CLOCK_MONOTONIC, &value);
    return static_cast<int64_t>(value.tv_sec) * 1000000000LL + value.tv_nsec;
}

// These fixtures use offsets asserted by Android 17's StructLayout_test.cpp.
// Production has no matching packet encoder, so tests exercise the decoder
// against an independently constructed publisher-side wire representation.
std::vector<uint8_t> Key(uint32_t seq = 0xa1b2c3d4) noexcept {
    std::vector<uint8_t> packet(104);
    Put32(packet, 0, 0);  // KEY
    Put32(packet, 4, seq);
    Put32(packet, 8, 777);  // eventId
    Put64(packet, 16, 1234567890123ULL);  // eventTime
    Put32(packet, 68, 1);  // action = UP
    Put32(packet, 72, 0x20);  // flags = CANCELED
    Put32(packet, 76, 4);  // keyCode = BACK
    Put32(packet, 88, 3);  // repeatCount
    return packet;
}

std::vector<uint8_t> Motion(uint32_t seq = 2, uint32_t pointers = 1) noexcept {
    std::vector<uint8_t> packet(168 + 144 * pointers);
    Put32(packet, 0, 1);  // MOTION
    Put32(packet, 4, seq);
    Put32(packet, 8, 888);
    Put32(packet, 12, pointers);
    Put64(packet, 16, 5000000);
    Put32(packet, 28, 0x1002);  // SOURCE_TOUCHSCREEN
    Put32(packet, 68, 0);  // action = DOWN
    PutFloat(packet, 136, std::numeric_limits<float>::quiet_NaN());
    PutFloat(packet, 140, std::numeric_limits<float>::quiet_NaN());
    PutFloat(packet, 144, 1);  // raw transform identity
    PutFloat(packet, 156, 1);
    // Serialized dsdx/dtdx/dtdy/dsdy/tx/ty. Deliberately asymmetric to catch
    // transposition errors when applying the window-coordinate transform.
    PutFloat(packet, 104, 2);
    PutFloat(packet, 108, 3);
    PutFloat(packet, 112, 5);
    PutFloat(packet, 116, 7);
    PutFloat(packet, 120, 11);
    PutFloat(packet, 124, 13);
    for (uint32_t i = 0; i < pointers; ++i) {
        const std::size_t at = 168 + i * 144;
        Put32(packet, at, i);
        Put32(packet, at + 4, 1);  // FINGER
        Put64(packet, at + 8, 0xc000000000000000ULL);  // Android axes X and Y
        PutFloat(packet, at + 16, 25);
        PutFloat(packet, at + 20, 30);
    }
    return packet;
}

std::vector<uint8_t> State(uint32_t type, uint32_t seq, bool enabled) noexcept {
    std::vector<uint8_t> packet(16);
    Put32(packet, 0, type);
    Put32(packet, 4, seq);
    Put32(packet, 8, 999);
    packet[12] = enabled ? 1 : 0;
    return packet;
}

std::vector<uint8_t> Drag(uint32_t seq) noexcept {
    std::vector<uint8_t> packet(24);
    Put32(packet, 0, 5);
    Put32(packet, 4, seq);
    Put32(packet, 8, 1000);
    PutFloat(packet, 12, 12.5F);
    PutFloat(packet, 16, -7);
    packet[20] = 1;
    return packet;
}

class Pair {
public:
    Pair() noexcept {
        int fds[2];
        if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, fds) != 0) {
            std::fputs("socketpair failed\n", stderr);
            std::exit(2);
        }
        server = fds[0];
        std::string error;
        if (!channel.adoptSocket(fds[1], "host input fixture", &error)) {
            close(server);
            std::fprintf(stderr, "fixture adoption failed: %s\n", error.c_str());
            std::exit(2);
        }
    }
    ~Pair() noexcept { close(server); }
    Pair(const Pair&) = delete;
    Pair& operator=(const Pair&) = delete;
    void send(const std::vector<uint8_t>& bytes) noexcept {
        const ssize_t result = ::send(server, bytes.data(), bytes.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
        Check(result == static_cast<ssize_t>(bytes.size()), "publish complete input fixture packet");
    }
    bool acknowledgement(std::array<uint8_t, 24>* bytes) noexcept {
        std::array<uint8_t, 25> packet{};
        const ssize_t count = recv(server, packet.data(), packet.size(), MSG_DONTWAIT);
        if (count != 24) return false;
        std::copy(packet.begin(), packet.begin() + 24, bytes->begin());
        return true;
    }
    int server = -1;
    execapp::InputChannel channel;
};

void CheckAck(Pair& pair, uint32_t seq, bool handled, int64_t before, int64_t after) noexcept {
    std::array<uint8_t, 24> packet{};
    const bool received = pair.acknowledgement(&packet);
    Check(received, "receive exact 24-byte FINISHED acknowledgement");
    if (!received) return;
    Check(Get32(packet.data()) == 2 && Get32(packet.data() + 4) == seq,
          "acknowledge original input sequence with FINISHED type");
    Check(packet[8] == static_cast<uint8_t>(handled), "acknowledgement preserves handled result");
    bool padding_zero = true;
    for (std::size_t i = 9; i < 16; ++i) padding_zero &= packet[i] == 0;
    Check(padding_zero, "FINISHED alignment padding is sanitized");
    const auto timestamp = static_cast<int64_t>(Get64(packet.data() + 16));
    Check(timestamp >= before && timestamp <= after, "FINISHED contains actual monotonic consume time");
}

void TestKeyAndAck() noexcept {
    Pair pair;
    Check((fcntl(pair.channel.fd(), F_GETFL) & O_NONBLOCK) != 0, "input socket is nonblocking");
    Check((fcntl(pair.channel.fd(), F_GETFD) & FD_CLOEXEC) != 0, "input socket is close-on-exec");
    pair.send(Key());
    const int64_t before = Now();
    execapp::InputEvent decoded;
    int calls = 0;
    std::string error;
    Check(pair.channel.drain([&](const auto& event) noexcept { decoded = event; ++calls; return true; }, &error),
          "drain a key event");
    const int64_t after = Now();
    Check(calls == 1 && decoded.kind == execapp::InputEventKind::Key,
          "deliver exactly one key callback");
    Check(decoded.key_code == 4 && decoded.action == 1 && decoded.flags == 0x20,
          "decode key action, BACK code, and canceled flag at correct offsets");
    Check(decoded.repeat_count == 3, "decode key repeat count at the source-pinned offset");
    Check(decoded.event_id == 777 && decoded.event_time_ns == 1234567890123LL,
          "decode event identity and 64-bit timestamp");
    CheckAck(pair, 0xa1b2c3d4, true, before, after);
    Check(!pair.channel.wantsWrite(), "completed ACK leaves no write interest");
    Check(pair.channel.drain([&](const auto&) noexcept { ++calls; return true; }, &error) && calls == 1,
          "empty nonblocking drain does not repeat callbacks");
}

void TestEventKinds() noexcept {
    Pair pair;
    pair.send(Motion(100, 2));
    pair.send(State(3, 101, true));
    pair.send(State(4, 102, false));
    pair.send(Drag(103));
    pair.send(State(7, 104, true));
    std::vector<execapp::InputEvent> events;
    std::string error;
    const int64_t before = Now();
    Check(pair.channel.drain([&](const auto& event) noexcept {
        events.push_back(event);
        return event.kind == execapp::InputEventKind::Motion;
    }, &error), "drain motion and all dispatcher state-event kinds");
    const int64_t after = Now();
    Check(events.size() == 5, "receive five distinct dispatcher events");
    if (events.size() == 5) {
        Check(events[0].kind == execapp::InputEventKind::Motion && events[0].pointer_count == 2 &&
                  events[0].action == 0, "decode multi-pointer motion DOWN");
        Check(events[0].x == 151 && events[0].y == 348,
              "decode packed axes and apply non-symmetric window transform correctly");
        Check(events[1].kind == execapp::InputEventKind::Focus && events[1].enabled,
              "decode focus state");
        Check(events[2].kind == execapp::InputEventKind::Capture && !events[2].enabled,
              "decode pointer-capture state");
        Check(events[3].kind == execapp::InputEventKind::Drag && events[3].enabled &&
                  events[3].x == 12.5F && events[3].y == -7, "decode drag coordinates and exit state");
        Check(events[4].kind == execapp::InputEventKind::TouchMode && events[4].enabled,
              "decode touch-mode state");
    }
    for (uint32_t seq = 100; seq <= 104; ++seq) CheckAck(pair, seq, seq == 100, before, after);
}

void RejectPacket(std::vector<uint8_t> packet, const char* description) noexcept {
    Pair pair;
    pair.send(packet);
    int callbacks = 0;
    std::string error;
    Check(!pair.channel.drain([&](const auto&) noexcept { ++callbacks; return true; }, &error), description);
    Check(!error.empty() && callbacks == 0, "malformed packet fails explicitly before callback");
    uint8_t response[24];
    Check(recv(pair.server, response, sizeof(response), MSG_DONTWAIT) < 0 &&
              (errno == EAGAIN || errno == EWOULDBLOCK),
          "do not fabricate FINISHED acknowledgement for malformed input");
}

void TestMalformedPackets() noexcept {
    RejectPacket({1, 2, 3}, "reject short InputTransport header");
    auto packet = Key();
    packet.pop_back();
    RejectPacket(packet, "reject short key packet");
    packet = Key();
    packet.push_back(0);
    RejectPacket(packet, "reject oversized key packet");
    packet.assign(8, 0);
    Put32(packet, 0, 999);
    Put32(packet, 4, 1);
    RejectPacket(packet, "reject unknown wire type");
    RejectPacket(Motion(1, 0), "reject zero motion pointer count");
    RejectPacket(Motion(1, 17), "detect truncated oversized datagram with MSG_TRUNC");
    packet = Motion();
    Put32(packet, 12, 2);
    RejectPacket(packet, "reject pointer-count versus packet-size mismatch");
    packet = Motion();
    Put64(packet, 176, UINT64_MAX);
    RejectPacket(packet, "reject more axes than PointerCoords stores");
    packet = Motion();
    Put32(packet, 168, 32);
    RejectPacket(packet, "reject out-of-range pointer ID");
    packet = Motion(1, 2);
    Put32(packet, 312, 0);
    RejectPacket(packet, "reject duplicate pointer IDs");
    packet = Motion();
    Put32(packet, 68, 0x105);  // POINTER_DOWN index 1, only one pointer present.
    RejectPacket(packet, "reject out-of-range action pointer index");
    packet = State(3, 1, true);
    packet[12] = 2;
    RejectPacket(packet, "reject noncanonical state boolean");
    packet = Key(0);
    RejectPacket(packet, "reject reserved sequence zero");
    packet.assign(24, 0);
    Put32(packet, 0, 2);
    Put32(packet, 4, 1);
    RejectPacket(packet, "reject wrong-direction FINISHED packet");
    packet.assign(32, 0);
    Put32(packet, 0, 6);
    Put32(packet, 4, 1);
    RejectPacket(packet, "reject wrong-direction TIMELINE packet");
}

void TestBackpressure() noexcept {
    Pair pair;
    const int buffer_size = 1024;
    Check(setsockopt(pair.channel.fd(), SOL_SOCKET, SO_SNDBUF, &buffer_size, sizeof(buffer_size)) == 0,
          "limit input return queue for backpressure test");
    std::array<uint8_t, 32> filler{};
    int sent_packets = 0;
    while (sent_packets < 65536) {
        const ssize_t sent = send(pair.channel.fd(), filler.data(), filler.size(),
                                  MSG_DONTWAIT | MSG_NOSIGNAL);
        if (sent < 0) break;
        ++sent_packets;
    }
    Check(sent_packets > 0 && sent_packets < 65536 && (errno == EAGAIN || errno == EWOULDBLOCK),
          "fill socket return queue without blocking");
    pair.send(Key(4321));
    pair.send(Key(4322));
    int callbacks = 0;
    std::string error;
    const int64_t before = Now();
    Check(pair.channel.drain([&](const auto&) noexcept { ++callbacks; return true; }, &error),
          "ACK backpressure is not a transport failure");
    Check(callbacks == 1 && pair.channel.wantsWrite(), "retain unsent ACK and request POLLOUT");
    Check(pair.channel.drain_events([&](const auto&) noexcept { ++callbacks; return false; }).has_value() && callbacks == 1,
          "unwritable ACK stops consumption of later queued events");
    int received_packets = 0;
    while (recv(pair.server, filler.data(), filler.size(), MSG_DONTWAIT) > 0) ++received_packets;
    Check(received_packets == sent_packets, "remove only test filler packets");
    Check(pair.channel.drain([&](const auto&) noexcept { ++callbacks; return false; }, &error),
          "retry queued ACK when socket becomes writable");
    const int64_t after = Now();
    Check(callbacks == 2 && !pair.channel.wantsWrite(), "ACK retry then next event invokes each callback once");
    CheckAck(pair, 4321, true, before, after);
    CheckAck(pair, 4322, false, before, after);
}

void TestLifetimeAndErrors() noexcept {
    int fds[2];
    Check(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0, "create wrong-type socket fixture");
    execapp::InputChannel channel;
    std::string error;
    Check(!channel.adoptSocket(fds[1], "wrong socket", &error), "reject byte-stream input socket");
    Check(fcntl(fds[1], F_GETFD) < 0 && errno == EBADF, "failed adoption closes owned FD");
    close(fds[0]);
    Check(!channel.drain({}, &error), "unopened channel cannot report successful input processing");

    Pair pair;
    const int original = pair.channel.fd();
    execapp::InputChannel moved(std::move(pair.channel));
    Check(pair.channel.fd() == -1 && moved.fd() == original, "move transfers socket ownership");
    moved.reset();
    Check(fcntl(original, F_GETFD) < 0 && errno == EBADF, "reset closes input socket");


}

void set_axes(std::vector<std::uint8_t>& packet, std::uint32_t pointer,
              std::initializer_list<std::pair<unsigned, float>> axes) noexcept {
    const auto offset = 168 + pointer * 144;
    std::uint64_t mask = 0;
    std::size_t index = 0;
    for (const auto& [axis, value] : axes) {
        mask |= std::uint64_t{1} << (63 - axis);
        PutFloat(packet, offset + 16 + 4 * index++, value);
    }
    Put64(packet, offset + 8, mask);
}

void set_transform(std::vector<std::uint8_t>& packet, std::size_t offset,
                   std::array<float, 6> values) noexcept {
    for (std::size_t index = 0; index < values.size(); ++index) {
        PutFloat(packet, offset + 4 * index, values[index]);
    }
}

void test_complete_metadata() noexcept {
    auto key = Key(3);
    Put32(key, 24, 42);
    Put32(key, 28, 0x101);
    Put32(key, 32, 7);
    Put32(key, 80, 106);
    Put32(key, 84, 0x1042);
    Put64(key, 96, 1234567890000ULL);
    const auto decoded_key = execapp::decode_input_packet(key);
    Check(decoded_key.has_value(), "decode complete key metadata");
    if (decoded_key) {
        Check(decoded_key->device_id == 42 && decoded_key->source == 0x101 && decoded_key->display_id == 7,
              "key device/source/display offsets match pinned source");
        Check(decoded_key->scan_code == 106 && decoded_key->meta_state == 0x1042 &&
              decoded_key->down_time_ns == 1234567890000LL, "key scan/modifier/down-time offsets match pinned source");
    }
    auto packet = Motion(4, 2);
    Put32(packet, 24, 68);
    Put32(packet, 28, 0x4002); // stylus
    Put32(packet, 32, 8);
    Put32(packet, 68, 0x106);
    Put32(packet, 72, 0x20);
    Put32(packet, 76, 0x1a0); // orientation + directional + canceled
    Put32(packet, 80, 0x202);
    Put32(packet, 84, 0x21);
    packet[88] = 5;
    Put32(packet, 92, 9);
    Put64(packet, 96, 4000000);
    PutFloat(packet, 128, 0.5F);
    PutFloat(packet, 132, 0.25F);
    PutFloat(packet, 136, 3);
    PutFloat(packet, 140, 4);
    Put32(packet, 168, 31);
    Put32(packet, 172, 4);
    packet[304] = 1;
    Put32(packet, 312, 7);
    Put32(packet, 316, 2);
    set_axes(packet, 0, {{0, 25}, {1, 30}, {2, 0.75F}, {8, 0.25F}, {9, -2},
                         {10, 1.5F}, {24, 0.125F}, {25, 0.5F}, {27, 2}, {28, -1}, {63, 91}});
    set_axes(packet, 1, {{1, 3}, {2, 0.25F}, {52, 1.2F}});
    const auto decoded = execapp::decode_input_packet(packet);
    Check(decoded.has_value(), "decode complete multi-pointer metadata");
    if (!decoded) return;
    Check(decoded->action_index == 1 && decoded->pointers[decoded->action_index].id == 7,
          "POINTER_UP index resolves changing stable pointer ID");
    Check(decoded->device_id == 68 && decoded->source == 0x4002 && decoded->display_id == 8,
          "motion device/source/display preserved");
    Check(decoded->action_button == 0x20 && decoded->flags == 0x1a0 && decoded->meta_state == 0x202 &&
          decoded->button_state == 0x21 && decoded->classification == 5 && decoded->edge_flags == 9,
          "motion buttons/cancel/modifiers/classification/edge flags preserved");
    Check(decoded->down_time_ns == 4000000 && decoded->x_precision == 0.5F && decoded->y_precision == 0.25F,
          "motion down-time and precision offsets preserved");
    Check(decoded->cursor_position && decoded->cursor_position->x == 29 && decoded->cursor_position->y == 56,
          "cursor gets its own window transform, not pointer zero coordinates");
    const auto& first = decoded->pointers[0];
    Check(first.id == 31 && first.tool_type == jl::view::ToolType::eraser() && first.resampled,
          "ID 31, eraser and resampled flag survive decoding");
    Check(first.device_axes.contains(63) && first.device_axes.value(63) == 91 &&
          first.device_axes.value(2) == 0.75F && first.device_axes.value(24) == 0.125F &&
          first.device_axes.value(25) == 0.5F, "packed axes retain high axis, pressure, distance and tilt");
    Check(first.axis_value(9) == -2 && first.axis_value(10) == 1.5F, "horizontal/vertical scroll is not coordinate transformed");
    Check(first.axis_value(27) == 1 && first.axis_value(28) == 3, "relative axes rotate/scale without translation");
    Check(first.raw_axis_value(0) == 25 && first.raw_axis_value(1) == 30,
          "compat raw uses independent raw transform");
    const auto& second = decoded->pointers[1];
    Check(second.tool_type == jl::view::ToolType::stylus() && second.coordinates.x == 20 && second.coordinates.y == 34,
          "every pointer transformed including Y-only packed data");
    Check(second.device_axes.value(2) == 0.25F && second.device_axes.value(52) == 1.2F,
          "second pointer pressure and pinch-scale axes survive");
    packet.assign(packet.size(), 0);
    Check(first.device_axes.value(63) == 91, "decoded snapshot owns its storage after packet buffer changes");
}

void test_axes_and_tools() noexcept {
    auto packet = Motion(11, 16);
    Put32(packet, 28, 0x01000010); // joystick: no window transform
    for (std::uint32_t pointer = 0; pointer < 16; ++pointer) {
        const auto offset = 168 + pointer * 144;
        Put32(packet, offset, 31 - pointer);
        std::uint64_t bits = 0;
        for (unsigned index = 0; index < 30; ++index) {
            const unsigned axis = index * 2 + 5; // axis 63 included; sparse packed order
            bits |= std::uint64_t{1} << (63 - axis);
            PutFloat(packet, offset + 16 + index * 4, static_cast<float>(100 * pointer + axis));
        }
        Put64(packet, offset + 8, bits);
    }
    const auto decoded = execapp::decode_input_packet(packet);
    Check(decoded && decoded->pointer_count == 16, "maximum 16-pointer /30-axis packet accepted");
    if (decoded) {
        for (unsigned pointer = 0; pointer < 16; ++pointer) {
            Check(decoded->pointers[pointer].id == static_cast<int>(31 - pointer), "all maximum-packet pointer IDs preserved");
            for (unsigned index = 0; index < 30; ++index) {
                const unsigned axis = index * 2 + 5;
                Check(decoded->pointers[pointer].device_axes.contains(axis) &&
                      decoded->pointers[pointer].axis_value(axis) == static_cast<float>(100 * pointer + axis),
                      "all maximum-packet sparse axis values preserved");
            }
        }
    }
    using jl::view::ToolType;
    const std::array tools{ToolType::unknown(), ToolType::finger(), ToolType::stylus(),
                          ToolType::mouse(), ToolType::eraser(), ToolType::palm()};
    for (std::size_t code = 0; code < tools.size(); ++code) {
        auto one = Motion();
        Put32(one, 172, static_cast<std::uint32_t>(code));
        const auto event = execapp::decode_input_packet(one);
        Check(event && event->pointers[0].tool_type == tools[code], "all supported tool identities decoded");
    }
    auto unknown = Motion();
    Put32(unknown, 172, 99);
    const auto event = execapp::decode_input_packet(unknown);
    Check(event && event->pointers[0].tool_type == ToolType::unknown() && event->pointers[0].native_tool_type == 99,
          "unknown vendor tool code remains available without inventing a known tool");
}

void test_coordinate_sources() noexcept {
    for (const std::uint32_t source : {0x01000010U, 0x00100008U, 0x00020004U}) {
        auto packet = Motion();
        Put32(packet, 28, source);
        set_axes(packet, 0, {{0, 0.125F}, {1, -0.25F}, {8, 0.75F}, {27, 2}, {28, -3}});
        const auto decoded = execapp::decode_input_packet(packet);
        Check(decoded && decoded->x == 0.125F && decoded->y == -0.25F &&
              decoded->pointers[0].axis_value(8) == 0.75F && decoded->pointers[0].axis_value(27) == 2 &&
              decoded->pointers[0].axis_value(28) == -3,
              "joystick/touchpad/relative mouse bypass window and orientation transforms");
    }
    auto packet = Motion();
    Put32(packet, 28, 0x10004); // trackball: rotate/scale, but no absolute offset
    const auto trackball = execapp::decode_input_packet(packet);
    Check(trackball && trackball->x == 140 && trackball->y == 335,
          "trackball transform excludes window translation");
    packet = Motion();
    set_transform(packet, 104, {1, 0, 0, 1, 0, 0});
    set_axes(packet, 0, {{0, 0.99997F}, {1, -0.99997F}, {8, 0.5F}});
    auto event = execapp::decode_input_packet(packet);
    Check(event && event->x == 1 && event->y == -1, "absolute coordinates round at Android's 1/1024 precision");
    Check(event && event->pointers[0].axis_value(8) == 0, "unsupported orientation reports zero despite stored raw axis");
    Put32(packet, 76, 0x180);
    set_transform(packet, 104, {0, -1, 1, 0, 11, 13});
    set_axes(packet, 0, {{0, 25}, {1, 30}, {8, 0.0F}, {27, 2}, {28, 3}});
    event = execapp::decode_input_packet(packet);
    Check(event && event->x == -19 && event->y == 38, "rotated window coordinates preserve translation");
    Check(event && std::abs(event->pointers[0].axis_value(8) - 1.57079632679F) < 0.00001F,
          "directional pen orientation rotates clockwise from vertical");
    Check(event && event->pointers[0].axis_value(27) == -3 && event->pointers[0].axis_value(28) == 2,
          "relative movement rotates without absolute translation");
    set_transform(packet, 104, {-1, 0, 0, -1, 0, 0});
    Put32(packet, 76, 0x80);
    event = execapp::decode_input_packet(packet);
    Check(event && std::abs(event->pointers[0].axis_value(8)) < 0.00001F,
          "nondirectional orientation folds back to the half-pi range");
    Put32(packet, 76, 0x180);
    event = execapp::decode_input_packet(packet);
    Check(event && std::abs(std::abs(event->pointers[0].axis_value(8)) - 3.14159265359F) < 0.00001F,
          "directional orientation retains the full pi range");
    packet = Motion();
    Check(!execapp::decode_input_packet(packet)->cursor_position, "NaN cursor sentinel maps to absent position");
}

void test_all_bounds() noexcept {
    for (const auto& full : {Key(), Motion()}) {
        for (std::size_t size = 0; size < full.size(); ++size) {
            const auto result = execapp::decode_input_packet(std::span(full).first(size));
            Check(!result && result.error().code == execapp::InputErrorCode::malformed_packet(),
                  "every truncated packet prefix rejected before an out-of-bounds read");
        }
    }
    auto packet = Motion(1, 2);
    packet[448] = 2;
    RejectPacket(packet, "reject invalid resampled byte in nonprimary pointer");
    packet = Motion();
    Put32(packet, 168, 0xffffffffU);
    RejectPacket(packet, "reject negative pointer ID before shift");
    packet = Motion();
    Put32(packet, 12, 0xffffffffU);
    RejectPacket(packet, "reject overflowing pointer count before size multiplication");
    packet = Motion(1, 2);
    Put64(packet, 320, 0xfffffffe00000000ULL); // 31 packed axes
    RejectPacket(packet, "reject excess axes on nonprimary pointer");
}

void test_pointer_reordering_and_control_ack() noexcept {
    Pair pair;
    auto first = Motion(201, 2);
    Put32(first, 68, 0x105);
    Put32(first, 168, 9);
    Put32(first, 312, 2);
    auto reordered = Motion(202, 2);
    Put32(reordered, 68, 0x106);
    Put32(reordered, 168, 2);
    Put32(reordered, 312, 9);
    auto cancel = reordered;
    Put32(cancel, 4, 203);
    Put32(cancel, 68, 3);
    pair.send(first);
    pair.send(reordered);
    pair.send(cancel);
    pair.send(State(3, 204, false));
    pair.send(State(4, 205, false));
    std::vector<execapp::InputEvent> events;
    const auto before = Now();
    const auto result = pair.channel.drain_events([&](const auto& event) noexcept {
        events.push_back(event);
        return event.kind == execapp::InputEventKind::Motion;
    });
    Check(result.has_value() && events.size() == 5, "reordered pointers/cancel/focus loss/capture loss all delivered");
    if (events.size() == 5) {
        Check(events[0].pointers[1].id == 2 && events[1].pointers[1].id == 9,
              "action index follows packet ordering without confusing stable pointer IDs");
        Check(events[2].action == 3 && events[2].pointers[0].id == 2 && events[2].pointers[1].id == 9,
              "cancel retains all active pointers, without synthetic releases");
        Check(!events[3].enabled && !events[4].enabled, "focus/capture loss remains explicit control events");
    }
    for (std::uint32_t seq = 201; seq <= 205; ++seq) CheckAck(pair, seq, seq < 204, before, Now());
    std::array<std::uint8_t, 24> extra{};
    Check(!pair.acknowledgement(&extra), "exactly one FINISHED for each accepted packet");
}

void test_error_results_and_empty_callback() noexcept {
    Pair callback_error;
    callback_error.send(Key(69));
    const auto callback_before = Now();
    const auto failed_callback = callback_error.channel.drain_events(
        [](const auto&) noexcept -> execapp::InputResult<bool> {
            return std::unexpected(execapp::InputError{
                execapp::InputErrorCode::callback_failure(), 17, "recoverable callback failure"});
        });
    Check(!failed_callback && failed_callback.error().code == execapp::InputErrorCode::callback_failure() &&
          failed_callback.error().native_status == 17, "recoverable callback error returns without throwing");
    CheckAck(callback_error, 69, false, callback_before, Now());
    execapp::InputChannel empty;
    auto result = empty.drain_events({});
    Check(!result && result.error().code == execapp::InputErrorCode::invalid_channel(),
          "typed unopened-channel failure");
    result = empty.adopt_socket(-1, "negative");
    Check(!result && result.error().code == execapp::InputErrorCode::invalid_channel(), "typed invalid FD failure");
    Pair pair;
    pair.send(Key(71));
    const auto before = Now();
    Check(pair.channel.drain_events({}).has_value(), "empty callback accepts transport and leaves event unhandled");
    CheckAck(pair, 71, false, before, Now());
    close(std::exchange(pair.server, -1));
    result = pair.channel.drain_events({});
    Check(!result && result.error().code == execapp::InputErrorCode::peer_closed(), "typed peer-closed receive failure");
    Pair ack_failure;
    ack_failure.send(Key(72));
    result = ack_failure.channel.drain_events([&](const auto&) noexcept {
        close(std::exchange(ack_failure.server, -1));
        return true;
    });
    Check(!result && result.error().code == execapp::InputErrorCode::socket_failure() &&
          result.error().native_status == EPIPE && ack_failure.channel.wantsWrite(),
          "failed FINISHED preserves native errno and unsent ACK without SIGPIPE");
}

}  // namespace

int main() noexcept {
    TestKeyAndAck();
    TestEventKinds();
    TestMalformedPackets();
    TestBackpressure();
    TestLifetimeAndErrors();
    test_complete_metadata();
    test_axes_and_tools();
    test_coordinate_sources();
    test_all_bounds();
    test_pointer_reordering_and_control_ack();
    test_error_results_and_empty_callback();
    std::printf("input_channel_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
