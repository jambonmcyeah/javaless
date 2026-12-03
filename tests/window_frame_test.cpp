#include "backend/android17/view/runtime/frame_acknowledgement.hpp"
#include "backend/android17/view/runtime/window_bounds.hpp"
#include <android/binder_parcel.h>

#include <array>
#include <cstdio>
#include <limits>
#include <utility>
#include <vector>

struct AIBinder { int identity; };
struct AParcel {};

namespace {
int checks = 0;
int failures = 0;
int fail_step = -1;
int operation = 0;
int live_parcels = 0;
AIBinder* observed_session = nullptr;
AIBinder* observed_window = nullptr;
transaction_code_t observed_code = 0;
binder_flags_t observed_flags = 0;
std::vector<std::int32_t> written;

void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", description); }
}
binder_status_t next_status() noexcept {
    const auto current = operation++;
    return current == fail_step ? -1000 - current : STATUS_OK;
}

void checked_extents() noexcept {
    using backend::android17::view::detail::window_extent;
    constexpr auto low = std::numeric_limits<std::int32_t>::min();
    constexpr auto high = std::numeric_limits<std::int32_t>::max();
    const auto extreme_origin = window_extent(low, high - 1, low + 1, high);
    check(extreme_origin && *extreme_origin == core::semantic::Extent{1, 1}, "extreme origins preserve valid small dimensions");
    const auto limit = window_extent(-8192, -8192, 8192, 8192);
    check(limit && *limit == core::semantic::Extent{16384, 16384}, "exact window dimension limit is accepted");
    for (const auto bounds : std::array{
            std::array{low, 0, high, 1}, std::array{0, low, 1, high},
            std::array{high, 0, low, 1}, std::array{0, high, 1, low},
            std::array{0, 0, 16385, 1}, std::array{0, 0, 1, 16385},
            std::array{0, 0, 0, 1}, std::array{0, 0, 1, 0}, std::array{0, 0, -1, 1}}) {
        const auto rejected = window_extent(bounds[0], bounds[1], bounds[2], bounds[3]);
        check(!rejected && rejected.error().code == core::semantic::ErrorCode::invalid_argument(),
              "invalid or overflowing wire extent is rejected in the wide domain");
    }
}

void acknowledgements() noexcept {
    using backend::android17::view::detail::acknowledge_frame;
    AIBinder session{1};
    AIBinder window{2};
    for (const auto invalid : std::array{
            acknowledge_frame(nullptr, &window, 19, 7), acknowledge_frame(&session, nullptr, 19, 7),
            acknowledge_frame(&session, &window, 0, 7)}) {
        check(!invalid && invalid.error().code == core::semantic::ErrorCode::invalid_state(), "invalid ACK handles/code are reported before native calls");
    }
    check(operation == 0, "invalid ACK requests perform no native operation");
    for (int failure = 0; failure < 5; ++failure) {
        fail_step = failure;
        operation = 0;
        written.clear();
        const auto result = acknowledge_frame(&session, &window, 19, 73);
        check(!result && result.error().native_code == -1000 - failure,
              "each native ACK failure retains its exact status");
        check(operation == failure + 1 && live_parcels == 0,
              "failure stops the transaction immediately and releases all created parcels");
    }
    fail_step = -1;
    operation = 0;
    written.clear();
    const auto result = acknowledge_frame(&session, &window, 19, -1);
    check(result.has_value() && operation == 5 && live_parcels == 0, "successful ACK has complete parcel cleanup");
    check(observed_session == &session && observed_window == &window && observed_code == 19 && observed_flags == FLAG_ONEWAY,
          "ACK uses exact borrowed identities, installed transaction code and one-way flag");
    check(written == std::vector<std::int32_t>{0, -1}, "ACK preserves null transaction marker and original signed sync sequence");
}
} // namespace

extern "C" binder_status_t AIBinder_prepareTransaction(AIBinder* session, AParcel** parcel) noexcept {
    observed_session = session;
    *parcel = new AParcel;
    ++live_parcels;
    return next_status();
}
extern "C" void AParcel_delete(AParcel* parcel) noexcept { if (parcel) { delete parcel; --live_parcels; } }
extern "C" binder_status_t AParcel_writeStrongBinder(AParcel*, AIBinder* window) noexcept {
    observed_window = window; return next_status();
}
extern "C" binder_status_t AParcel_writeInt32(AParcel*, std::int32_t value) noexcept {
    written.push_back(value); return next_status();
}
extern "C" binder_status_t AIBinder_transact(AIBinder* session, transaction_code_t code,
        AParcel** input, AParcel** output, binder_flags_t flags) noexcept {
    observed_session = session;
    observed_code = code;
    observed_flags = flags;
    AParcel_delete(std::exchange(*input, nullptr));
    *output = new AParcel;
    ++live_parcels;
    return next_status();
}

int main() noexcept {
    checked_extents();
    acknowledgements();
    std::printf("window_frame_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
