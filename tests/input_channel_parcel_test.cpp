#include "backend/android17/view/runtime/input_channel.hpp"

#include <android/binder_parcel.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

namespace {

int checks = 0;
int failures = 0;
int descriptor_to_duplicate = -1;
int last_duplicate = -1;
binder_status_t descriptor_status = STATUS_OK;

void check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

void require(bool condition) noexcept {
    if (!condition) {
        std::fputs("input Parcel fixture infrastructure failed\n", stderr);
        std::exit(2);
    }
}

void put32(AParcel& parcel, std::int32_t value) noexcept {
    const auto offset = parcel.bytes.size();
    parcel.bytes.resize(offset + 4);
    for (unsigned i = 0; i < 4; ++i) {
        parcel.bytes[offset + i] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(value) >> (8 * i));
    }
}

void patch32(AParcel& parcel, std::size_t offset, std::int32_t value) noexcept {
    for (unsigned i = 0; i < 4; ++i) {
        parcel.bytes[offset + i] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(value) >> (8 * i));
    }
}

// Prefix makes rollback-to-entry different from an unconditional seek to zero.
// One four-byte fake PFD slot is deliberately not a serialized platform PFD.
[[nodiscard]] AParcel fixture(AIBinder* binder) noexcept {
    AParcel result;
    put32(result, 12345);
    put32(result, 1); // initialized
    put32(result, 0); // InputChannelCore length, filled below
    put32(result, 1); // UTF-16 name length
    put32(result, 'x'); // UTF-16 x + NUL
    put32(result, 7); // test-only descriptor slot
    result.binder_objects[static_cast<std::int32_t>(result.bytes.size())] = binder;
    result.bytes.resize(result.bytes.size() + 24);
    patch32(result, 8, static_cast<std::int32_t>(result.bytes.size() - 8));
    result.position = 4;
    return result;
}

struct SocketPair {
    std::array<int, 2> fds{};
    explicit SocketPair(int type = SOCK_SEQPACKET) noexcept {
        require(socketpair(AF_UNIX, type, 0, fds.data()) == 0);
    }
    ~SocketPair() noexcept {
        for (const auto fd : fds) if (fd >= 0) close(fd);
    }
    SocketPair(const SocketPair&) = delete;
    SocketPair& operator=(const SocketPair&) = delete;
};

void rollback_failures() noexcept {
    SocketPair original;
    SocketPair incoming;
    backend::android17::view::detail::InputChannel channel;
    const auto old_fd = std::exchange(original.fds[1], -1);
    require(channel.adopt_socket(old_fd, "existing").has_value());
    descriptor_to_duplicate = incoming.fds[1];
    AIBinder binder;
    const auto reject = [&](AParcel& parcel, const char* message) noexcept {
        last_duplicate = -1;
        const auto result = channel.read_from_parcel(&parcel);
        check(!result, message);
        check(parcel.position == 4, "failed read restores original nonzero Parcel position");
        check(channel.fd() == old_fd && channel.name() == "existing" && channel.token() == nullptr,
              "failed replacement leaves old channel and token unchanged");
        check(binder.references == 1, "failed read releases any temporary Binder reference");
        if (last_duplicate >= 0) {
            check(fcntl(last_duplicate, F_GETFD) == -1, "failed read closes duplicated PFD");
        }
    };
    auto packet = fixture(&binder);
    patch32(packet, 4, 0);
    reject(packet, "uninitialized channel rejected");
    packet = fixture(&binder);
    patch32(packet, 4, 2);
    reject(packet, "noncanonical initialized marker rejected");
    packet = fixture(&binder);
    patch32(packet, 8, 2);
    reject(packet, "undersized core frame rejected");
    packet = fixture(&binder);
    patch32(packet, 8, 0x7fffffff);
    reject(packet, "oversized core frame rejected without integer overflow");
    packet = fixture(&binder);
    packet.bytes.pop_back();
    reject(packet, "truncated framed core rejected");
    packet = fixture(&binder);
    patch32(packet, 8, 8); // name length is inside the core but its text is outside
    reject(packet, "channel name cannot borrow bytes beyond the core frame");
    packet = fixture(&binder);
    patch32(packet, 12, -1);
    reject(packet, "null channel name rejected");
    packet = fixture(&binder);
    descriptor_status = STATUS_BAD_VALUE;
    reject(packet, "native PFD status returned as typed failure");
    descriptor_status = STATUS_OK;
    packet = fixture(nullptr);
    reject(packet, "null required token rejected after PFD duplication");
    packet = fixture(&binder);
    packet.binder_objects.clear();
    reject(packet, "Binder read failure unwinds owned PFD");
    packet = fixture(&binder);
    put32(packet, 0);
    patch32(packet, 8, static_cast<std::int32_t>(packet.bytes.size() - 8));
    reject(packet, "unknown extra core field rejected after acquiring temporary token");
    SocketPair wrong(SOCK_STREAM);
    descriptor_to_duplicate = wrong.fds[1];
    packet = fixture(&binder);
    reject(packet, "wrong socket type unwinds PFD and token after complete parse");
    check(fcntl(old_fd, F_GETFD) >= 0, "all failed replacements preserve usable old FD");
}

void successful_transfer() noexcept {
    SocketPair incoming;
    descriptor_to_duplicate = incoming.fds[1];
    descriptor_status = STATUS_OK;
    AIBinder binder;
    auto packet = fixture(&binder);
    backend::android17::view::detail::InputChannel channel;
    const auto result = channel.read_from_parcel(&packet);
    check(result.has_value(), "complete core creates channel");
    check(channel.fd() == last_duplicate && channel.name() == "x" && channel.token() == &binder,
          "successful channel adopts duplicated FD and Binder identity");
    check(packet.position == static_cast<std::int32_t>(packet.bytes.size()), "successful read leaves cursor after framed core");
    check(binder.references == 2, "channel owns exactly the reference returned by NDK");
    const auto first_adopted = channel.fd();
    auto invalid_replacement = fixture(nullptr);
    const auto failed = channel.read_from_parcel(&invalid_replacement);
    check(!failed && channel.fd() == first_adopted && channel.token() == &binder &&
              binder.references == 2,
          "failed replacement preserves an existing owned Binder token");
    auto replacement = fixture(&binder);
    const auto replaced = channel.read_from_parcel(&replacement);
    check(replaced && channel.fd() != first_adopted && channel.token() == &binder &&
              binder.references == 2,
          "replacement acquires the aliased token before releasing the old reference");
    check(fcntl(first_adopted, F_GETFD) == -1,
          "successful replacement closes the old descriptor after validating the new one");
    const auto adopted = channel.fd();
    channel.reset();
    check(binder.references == 1 && channel.token() == nullptr, "reset releases one Binder reference");
    check(fcntl(adopted, F_GETFD) == -1 && fcntl(incoming.fds[1], F_GETFD) >= 0,
          "reset closes only adopted duplicate, not provider descriptor");
    const auto null = channel.read_from_parcel(nullptr);
    check(!null && null.error().code == backend::android17::view::detail::InputErrorCode::parcel_failure(), "null Parcel is typed failure");
}

} // namespace

extern "C" binder_status_t AParcel_readParcelFileDescriptor(const AParcel* parcel, int* value) noexcept {
    *value = -1;
    if (descriptor_status != STATUS_OK) return descriptor_status;
    std::int32_t placeholder = 0;
    if (auto status = AParcel_readInt32(parcel, &placeholder); status != STATUS_OK) return status;
    last_duplicate = dup(descriptor_to_duplicate);
    if (last_duplicate < 0) return STATUS_BAD_VALUE;
    *value = last_duplicate;
    return STATUS_OK;
}

int main() noexcept {
    rollback_failures();
    successful_transfer();
    std::printf("input_channel_parcel_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
