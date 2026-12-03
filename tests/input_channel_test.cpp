#include <backend/android17/view/input_channel.hpp>
#include <sdk/view/input_channel.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <cstdlib>
#include <type_traits>
#include <string>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

using Native = backend::android17::view::InputChannel;
using InputErrorCode = Native::Status;
struct ApplicationFailure { int id; const char* message; };
template<class Value> using InputResult = std::expected<Value, ApplicationFailure>;
static_assert(!std::is_default_constructible_v<InputErrorCode>);
static_assert(!std::is_constructible_v<InputErrorCode, int>);
static_assert(!std::is_convertible_v<InputErrorCode, int>);

void require(bool condition) noexcept {
    if (!condition) {
        std::fputs("input socket fixture infrastructure failed\n", stderr);
        std::exit(2);
    }
}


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
    Put32(packet, 68, 0);  // action = DOWN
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
        require(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, fds) == 0);
        server = fds[0];
        auto adopted = sdk::view::InputChannel<>::adopt_socket(fds[1], "host input fixture");
        require(adopted.has_value());
        channel = std::move(*adopted);
    }
    ~Pair() noexcept { if (server >= 0) close(server); }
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
    core::owned<sdk::view::InputChannel<>> channel;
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
    Check((fcntl(pair.channel->descriptor(), F_GETFL) & O_NONBLOCK) != 0, "input socket is nonblocking");
    Check((fcntl(pair.channel->descriptor(), F_GETFD) & FD_CLOEXEC) != 0, "input socket is close-on-exec");
    pair.send(Key());
    const int64_t before = Now();
    Native::Event decoded;
    int calls = 0;
    Check(pair.channel->drain([&](const auto& event) noexcept -> InputResult<bool> { decoded = event; ++calls; return true; }).has_value(),
          "drain a key event");
    const int64_t after = Now();
    Check(calls == 1 && decoded.kind == Native::Kind::key(),
          "deliver exactly one key callback");
    Check(decoded.key_code == 4 && decoded.action == 1 && decoded.flags == 0x20,
          "decode key action, BACK code, and canceled flag at correct offsets");
    Check(decoded.repeat_count == 3, "decode key repeat count at the source-pinned offset");
    Check(decoded.event_id == 777 && decoded.event_time_ns == 1234567890123LL,
          "decode event identity and 64-bit timestamp");
    CheckAck(pair, 0xa1b2c3d4, true, before, after);
    Check(!pair.channel->pending_acknowledgement(), "completed ACK leaves no write interest");
    Check(pair.channel->drain([&](const auto&) noexcept -> InputResult<bool> { ++calls; return true; }).has_value() && calls == 1,
          "empty nonblocking drain does not repeat callbacks");
}

void TestEventKinds() noexcept {
    Pair pair;
    pair.send(Motion(100, 2));
    pair.send(State(3, 101, true));
    pair.send(State(4, 102, false));
    pair.send(Drag(103));
    pair.send(State(7, 104, true));
    std::vector<Native::Event> events;
    const int64_t before = Now();
    Check(pair.channel->drain([&](const auto& event) noexcept -> InputResult<bool> {
        events.push_back(event);
        return event.kind == Native::Kind::motion();
    }).has_value(), "drain motion and all dispatcher state-event kinds");
    const int64_t after = Now();
    Check(events.size() == 5, "receive five distinct dispatcher events");
    if (events.size() == 5) {
        Check(events[0].kind == Native::Kind::motion() && events[0].pointer_count == 2 &&
                  events[0].action == 0, "decode multi-pointer motion DOWN");
        Check(events[0].x == 151 && events[0].y == 348,
              "decode packed axes and apply non-symmetric window transform correctly");
        Check(events[1].kind == Native::Kind::focus() && events[1].enabled,
              "decode focus state");
        Check(events[2].kind == Native::Kind::capture() && !events[2].enabled,
              "decode pointer-capture state");
        Check(events[3].kind == Native::Kind::drag() && events[3].enabled &&
                  events[3].x == 12.5F && events[3].y == -7, "decode drag coordinates and exit state");
        Check(events[4].kind == Native::Kind::touch_mode() && events[4].enabled,
              "decode touch-mode state");
    }
    for (uint32_t seq = 100; seq <= 104; ++seq) CheckAck(pair, seq, seq == 100, before, after);
}

void RejectPacket(std::vector<uint8_t> packet, const char* description) noexcept {
    Pair pair;
    pair.send(packet);
    int callbacks = 0;
    const auto result = pair.channel->drain([&](const auto&) noexcept -> InputResult<bool> { ++callbacks; return true; });
    Check(!result, description);
    Check(!result && result.error().index() == 0 && !std::get<0>(result.error()).detail.empty() && callbacks == 0,
          "malformed packet fails explicitly before callback");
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
    Check(setsockopt(pair.channel->descriptor(), SOL_SOCKET, SO_SNDBUF, &buffer_size, sizeof(buffer_size)) == 0,
          "limit input return queue for backpressure test");
    std::array<uint8_t, 32> filler{};
    int sent_packets = 0;
    while (sent_packets < 65536) {
        const ssize_t sent = send(pair.channel->descriptor(), filler.data(), filler.size(),
                                  MSG_DONTWAIT | MSG_NOSIGNAL);
        if (sent < 0) break;
        ++sent_packets;
    }
    Check(sent_packets > 0 && sent_packets < 65536 && (errno == EAGAIN || errno == EWOULDBLOCK),
          "fill socket return queue without blocking");
    pair.send(Key(4321));
    int callbacks = 0;
    const int64_t before = Now();
    Check(pair.channel->drain([&](const auto&) noexcept -> InputResult<bool> { ++callbacks; return true; }).has_value(),
          "ACK backpressure is not a transport failure");
    Check(callbacks == 1 && pair.channel->pending_acknowledgement(), "retain unsent ACK and request POLLOUT");
    int received_packets = 0;
    while (recv(pair.server, filler.data(), filler.size(), MSG_DONTWAIT) > 0) ++received_packets;
    Check(received_packets == sent_packets, "remove only test filler packets");
    Check(pair.channel->drain([&](const auto&) noexcept -> InputResult<bool> { ++callbacks; return false; }).has_value(),
          "retry queued ACK when socket becomes writable");
    const int64_t after = Now();
    Check(callbacks == 1 && !pair.channel->pending_acknowledgement(), "ACK retry never repeats application callback");
    CheckAck(pair, 4321, true, before, after);
}

void TestLifetimeAndErrors() noexcept {
    int fds[2];
    require(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    const auto rejected = sdk::view::InputChannel<>::adopt_socket(fds[1], "wrong socket");
    Check(!rejected && rejected.error().code == Native::Status::invalid_argument(),
          "reject byte-stream input socket with exact native status");
    Check(fcntl(fds[1], F_GETFD) < 0 && errno == EBADF, "failed adoption closes owned FD");
    close(fds[0]);
    sdk::view::InputChannel<> empty;
    Check(!empty.drain([](const Native::Event&) noexcept -> InputResult<bool> { return false; }),
          "unopened channel cannot report successful input processing");

    Pair pair;
    const int original = pair.channel->descriptor();
    auto borrowed = pair.channel.get();
    Check(borrowed.descriptor() == original, "view copy preserves identity");
    auto moved = std::move(pair.channel);
    Check(!pair.channel->valid() && moved->descriptor() == original, "owner move transfers socket obligation");
    moved.reset();
    Check(fcntl(original, F_GETFD) < 0 && errno == EBADF, "owner reset closes input socket");
    // borrowed is deliberately not dereferenced after release; its destructor
    // does not touch the dead channel and cannot release the FD a second time.

    Pair callback_failure;
    callback_failure.send(Key(77));
    const int64_t before = Now();
    const auto result = callback_failure.channel->drain([](const auto&) noexcept -> InputResult<bool> {
        return std::unexpected(ApplicationFailure{42, "intentional recoverable callback failure"});
    });
    Check(!result && result.error().index() == 1 && std::get<1>(result.error()).id == 42,
          "surface exact application error type and value without transport remapping");
    CheckAck(callback_failure, 77, false, before, Now());
}

void test_all_bounds() noexcept {
    for (const auto& full : {Key(), Motion()}) {
        for (std::size_t size = 0; size < full.size(); ++size) {
            const auto result = Native::decode_packet(std::span(full).first(size));
            Check(!result && result.error().code == Native::Status::malformed_packet(),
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

void test_error_results_and_empty_callback() noexcept {
    const auto unhandled = [](const Native::Event&) noexcept -> InputResult<bool> { return false; };
    sdk::view::InputChannel<> empty;
    const auto empty_result = empty.drain(unhandled);
    Check(!empty_result && empty_result.error().index() == 0 &&
              std::get<0>(empty_result.error()).code == Native::Status::invalid_state(),
          "typed unopened-channel failure");
    const auto negative = sdk::view::InputChannel<>::adopt_socket(-1, "negative");
    Check(!negative && negative.error().code == Native::Status::invalid_argument(), "typed invalid FD failure");
    Pair pair;
    pair.send(Key(71));
    const auto before = Now();
    Check(pair.channel->drain(unhandled).has_value(), "explicit unhandled callback accepts transport");
    CheckAck(pair, 71, false, before, Now());
    close(std::exchange(pair.server, -1));
    const auto closed = pair.channel->drain(unhandled);
    Check(!closed && closed.error().index() == 0 &&
              std::get<0>(closed.error()).code == Native::Status::peer_closed(), "typed peer-closed receive failure");
    Pair ack_failure;
    ack_failure.send(Key(72));
    const auto failed_ack = ack_failure.channel->drain([&](const auto&) noexcept -> InputResult<bool> {
        close(std::exchange(ack_failure.server, -1));
        return true;
    });
    Check(!failed_ack && failed_ack.error().index() == 0 &&
              std::get<0>(failed_ack.error()).code == Native::Status::socket_failure() &&
              std::get<0>(failed_ack.error()).native_status == EPIPE && ack_failure.channel->pending_acknowledgement(),
          "failed FINISHED preserves native errno and unsent ACK without SIGPIPE");
}

void test_delivery_order_and_reentry() noexcept {
    Pair pair;
    pair.send(Key(90));
    pair.send(Key(91));
    int callbacks = 0;
    const auto result = pair.channel->drain([&](const Native::Event&) noexcept -> InputResult<bool> {
        ++callbacks;
        const auto nested = pair.channel->drain([](const Native::Event&) noexcept -> InputResult<bool> { return true; });
        Check(!nested && nested.error().index() == 0 &&
                  std::get<0>(nested.error()).code == Native::Status::invalid_state(),
              "native outstanding delivery rejects recursive receive before outer ACK");
        return true;
    });
    Check(result && *result == 2 && callbacks == 2, "rejected re-entry leaves outer event order intact");
    CheckAck(pair, 90, true, 0, Now());
    CheckAck(pair, 91, true, 0, Now());

    int fds[2];
    require(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, fds) == 0);
    auto native = Native::adopt_socket(fds[1], "native delivery");
    require(native.has_value());
    const auto packet = Key(92);
    require(send(fds[0], packet.data(), packet.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(packet.size()));
    const auto received = (*native)->receive();
    require(received && received->has_value());
    auto altered = **received;
    ++altered.seq;
    const auto mismatched = (*native)->acknowledge(altered, true);
    Check(!mismatched && mismatched.error().code == Native::Status::invalid_argument(),
          "native ACK cannot acknowledge a different sequence");
    Check((*native)->acknowledge(**received, false).has_value(), "mismatched ACK does not consume outstanding delivery");
    const auto repeated = (*native)->acknowledge(**received, false);
    Check(!repeated && repeated.error().code == Native::Status::invalid_state(), "native delivery can be acknowledged only once");
    close(fds[0]);
}

}  // namespace

int main() noexcept {
    TestKeyAndAck();
    TestEventKinds();
    TestMalformedPackets();
    TestBackpressure();
    TestLifetimeAndErrors();
    test_all_bounds();
    test_error_results_and_empty_callback();
    test_delivery_order_and_reentry();
    std::printf("input_channel_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
