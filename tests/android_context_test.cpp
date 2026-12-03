#include "sdk/context.h"

#include <android/binder_ibinder.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <limits>
#include <thread>
#include <type_traits>

// This controlled transport tests request construction, failure mapping and
// ownership. It does not emulate Binder IPC or framework lifecycle behavior.
struct AIBinder { int identity; };
struct AParcel {
    AIBinder* token = nullptr;
    std::array<std::int32_t, 3> arguments{};
    std::size_t argument_count = 0;
};
struct AStatus {
    binder_exception_t exception;
    int native;
    const char* message;
};

namespace {
using jl::backend::android17::Context;
using jl::backend::android17::ContextState;
using Code = Context::Error::Code;

int checks = 0;
int failures = 0;
void expect(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
}

struct Scenario {
    int failure_step = 0;
    binder_status_t transport_error = -99;
    binder_exception_t exception = EX_NONE;
    int native = 0;
    const char* message = "remote diagnostic";
    bool accepted = true;
    bool missing_reply = false;
    bool missing_status = false;
    int steps = 0;
    int live_parcels = 0;
    int live_statuses = 0;
    int transactions = 0;
    transaction_code_t transaction_code = 0;
    binder_flags_t flags = 0;
    AIBinder* controller = nullptr;
    AIBinder* token = nullptr;
    std::array<std::int32_t, 3> arguments{};
    std::size_t argument_count = 0;

    binder_status_t step() noexcept {
        return ++steps == failure_step ? transport_error : STATUS_OK;
    }
} scenario;

void reset() noexcept {
    expect(scenario.live_parcels == 0 && scenario.live_statuses == 0,
           "the previous operation released all NDK temporary objects");
    scenario = {};
}

ContextState live(AIBinder& controller, AIBinder& token) noexcept {
    ContextState state;
    state.package_name = "dev.execapp.test";
    state.extent = {640, 480};
    state.activity_controller = &controller;
    state.activity_token = &token;
    state.finish_transaction = 1337;
    state.window_alive = true;
    state.capabilities.set(jl::semantic::Capability::activity_lifecycle());
    return state;
}

void test_views_and_wakeup() noexcept {
    AIBinder controller{1}, token{2};
    auto state = live(controller, token);
    Context context(state);
    auto copied = context;
    auto window = context.window();
    expect(context.package_name() == "dev.execapp.test", "package metadata uses the runtime snapshot");
    expect(context.capabilities().supports(jl::semantic::Capability::activity_lifecycle()), "capabilities use the runtime snapshot");
    context.release();
    expect(context.package_name().empty(), "release clears only this borrowed context");
    expect(copied.package_name() == "dev.execapp.test", "another borrowed context remains valid");
    expect(window.extent() == jl::semantic::Extent{640, 480}, "window extent is visible through a copied view");
    state.extent = {480, 640};
    expect(window.extent() == jl::semantic::Extent{480, 640}, "existing views observe the new window extent");
    state.wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    expect(state.wake_fd >= 0, "host eventfd opens");
    if (state.wake_fd < 0) return;
    expect(window.redraw().has_value() && state.redraw_requested, "redraw wakes the application loop");
    expect(window.redraw().has_value(), "an already pending redraw coalesces");
    std::uint64_t count = 0;
    expect(read(state.wake_fd, &count, sizeof(count)) == sizeof(count) && count == 1,
           "coalesced redraws produce one wakeup");
    state.redraw_requested = false;
    const auto full = std::numeric_limits<std::uint64_t>::max() - 1;
    expect(write(state.wake_fd, &full, sizeof(full)) == sizeof(full), "eventfd saturation fixture is valid");
    expect(window.redraw().has_value() && state.redraw_requested, "a saturated readable eventfd does not lose a redraw");
    expect(close(state.wake_fd) == 0, "eventfd closes");
    state.wake_fd = -1;
    state.redraw_requested = false;
    auto failed = window.redraw();
    expect(!failed && failed.error().native_code == EBADF && !state.redraw_requested,
           "a failed wake preserves native status and does not publish a redraw");
    state.window_alive = false;
    expect(window.extent() == jl::semantic::Extent{}, "a removed window has an empty extent");
    expect(!window.redraw(), "redraw after removal fails");
    state.destroyed = true;
    expect(!copied.finish(), "finish after teardown fails before IPC");
    expect(scenario.steps == 0, "view failures never enter the Binder transport");
    window.release();
    expect(!window.redraw(), "an empty view rejects redraw");
}

void test_finish() noexcept {
    AIBinder controller{1}, token{2};
    auto state = live(controller, token);
    Context context(state);
    reset();
    expect(context.finish().has_value(), "accepted finish returns success");
    expect(scenario.transactions == 1 && scenario.transaction_code == 1337 && scenario.flags == 0,
           "finish uses the captured transaction number in a synchronous request");
    expect(scenario.controller == &controller && scenario.token == &token,
           "finish uses the runtime's borrowed controller and activity token");
    expect(scenario.argument_count == 3 && scenario.arguments == std::array<std::int32_t, 3>{0, 0, 0},
           "finish writes canceled result, null Intent presence, and no task finish");
    expect(scenario.live_parcels == 0 && scenario.live_statuses == 0, "successful finish releases every temporary");

    // Preparation, token, each of three arguments, transaction, status header,
    // and accepted result are separate fallible NDK operations.
    for (int step = 1; step <= 8; ++step) {
        reset();
        scenario.failure_step = step;
        auto result = context.finish();
        expect(!result && result.error().native_code == -99, "each NDK failure preserves its native status");
        expect(scenario.steps == step, "serialization or reply failure stops further operations");
        expect(scenario.live_parcels == 0 && scenario.live_statuses == 0, "each NDK failure releases temporary ownership");
    }
    reset();
    scenario.failure_step = 6;
    scenario.transport_error = STATUS_PERMISSION_DENIED;
    auto denied = context.finish();
    expect(!denied && denied.error().code == Code::permission_denied(), "transport permission denial remains typed");
    reset();
    scenario.accepted = false;
    auto rejected = context.finish();
    expect(!rejected && rejected.error().code == Code::invalid_state(), "framework rejection never becomes fake success");
    for (const auto exception : {EX_SECURITY, EX_ILLEGAL_ARGUMENT, EX_ILLEGAL_STATE,
                                 EX_UNSUPPORTED_OPERATION, EX_SERVICE_SPECIFIC, EX_TRANSACTION_FAILED}) {
        reset();
        scenario.exception = exception;
        scenario.native = 42;
        auto remote = context.finish();
        expect(!remote && remote.error().message == "remote diagnostic", "remote exception text is retained");
        const auto expected_code = exception == EX_SECURITY ? Code::permission_denied()
            : exception == EX_ILLEGAL_ARGUMENT ? Code::invalid_argument()
            : exception == EX_ILLEGAL_STATE ? Code::invalid_state()
            : exception == EX_UNSUPPORTED_OPERATION ? Code::not_supported() : Code::platform_error();
        expect(!remote && remote.error().code == expected_code, "remote error semantics are preserved");
        expect(!remote && remote.error().native_code ==
            (exception == EX_SERVICE_SPECIFIC || exception == EX_TRANSACTION_FAILED ? 42 : exception),
            "service and transport error numbers survive the mapping");
    }
    reset();
    scenario.missing_reply = true;
    expect(!context.finish(), "a missing reply fails safely");
    reset();
    scenario.missing_status = true;
    expect(!context.finish(), "a missing status fails safely");
    reset();
    bool wrong_thread_rejected = false;
    std::thread worker([&]() noexcept {
        auto result = context.finish();
        wrong_thread_rejected = !result && result.error().code == Code::invalid_state();
    });
    worker.join();
    expect(wrong_thread_rejected && scenario.steps == 0, "another thread cannot drive activity IPC");
    state.finish_transaction = 0;
    expect(!context.finish() && scenario.steps == 0, "undiscovered transaction IDs are never used");
    state.finish_transaction = 1337;
    state.activity_token = nullptr;
    expect(!context.finish() && scenario.steps == 0, "a missing activity token fails before IPC");
    reset();
}
} // namespace

extern "C" {
void AParcel_delete(AParcel* parcel) noexcept {
    if (parcel) { --scenario.live_parcels; delete parcel; }
}
binder_status_t AIBinder_prepareTransaction(AIBinder* controller, AParcel** input) noexcept {
    scenario.controller = controller;
    *input = new AParcel;
    ++scenario.live_parcels;
    return scenario.step();
}
binder_status_t AParcel_writeStrongBinder(AParcel* parcel, AIBinder* token) noexcept {
    parcel->token = token;
    return scenario.step();
}
binder_status_t AParcel_writeInt32(AParcel* parcel, std::int32_t value) noexcept {
    if (parcel->argument_count >= parcel->arguments.size()) return STATUS_BAD_VALUE;
    parcel->arguments[parcel->argument_count++] = value;
    return scenario.step();
}
binder_status_t AIBinder_transact(AIBinder* controller, transaction_code_t code, AParcel** input,
                                 AParcel** output, binder_flags_t flags) noexcept {
    ++scenario.transactions;
    scenario.controller = controller;
    scenario.transaction_code = code;
    scenario.flags = flags;
    scenario.token = (*input)->token;
    scenario.arguments = (*input)->arguments;
    scenario.argument_count = (*input)->argument_count;
    AParcel_delete(*input);
    *input = nullptr;
    if (!scenario.missing_reply) { *output = new AParcel; ++scenario.live_parcels; }
    return scenario.step();
}
binder_status_t AParcel_readStatusHeader(const AParcel*, AStatus** status) noexcept {
    if (!scenario.missing_status) {
        *status = new AStatus{scenario.exception, scenario.native, scenario.message};
        ++scenario.live_statuses;
    }
    return scenario.step();
}
binder_status_t AParcel_readBool(const AParcel*, bool* value) noexcept { *value = scenario.accepted; return scenario.step(); }
bool AStatus_isOk(const AStatus* status) noexcept { return status->exception == EX_NONE; }
binder_exception_t AStatus_getExceptionCode(const AStatus* status) noexcept { return status->exception; }
std::int32_t AStatus_getServiceSpecificError(const AStatus* status) noexcept { return status->native; }
binder_status_t AStatus_getStatus(const AStatus* status) noexcept { return status->native; }
const char* AStatus_getMessage(const AStatus* status) noexcept { return status->message; }
void AStatus_delete(AStatus* status) noexcept {
    if (status) { --scenario.live_statuses; delete status; }
}
}

int main() noexcept {
    test_views_and_wakeup();
    test_finish();
    std::printf("Android Context: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
