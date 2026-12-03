#include "sdk/context.h"

#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#include <android/binder_status.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

namespace jl::backend::android17 {
namespace {

using Error = Context::Error;
using Code = Error::Code;
using Status = std::expected<void, Error>;

[[nodiscard]] Error error(Code code, std::string_view operation, int native = 0) noexcept {
    return {code, std::string(operation), native};
}

[[nodiscard]] Status require_application_thread(const ContextState* state) noexcept {
    if (!state || state->destroyed) {
        return std::unexpected(error(Code::invalid_state(), "The activity context is not live"));
    }
    if (std::this_thread::get_id() != state->application_thread) {
        return std::unexpected(error(Code::invalid_state(), "This operation requires the application thread"));
    }
    return {};
}

[[nodiscard]] Status checked(binder_status_t status, std::string_view operation) noexcept {
    if (status == STATUS_OK) return {};
    const auto code = status == STATUS_PERMISSION_DENIED ? Code::permission_denied() : Code::platform_error();
    return std::unexpected(error(code, operation, status));
}

// AIBinder_transact consumes input, nulls its slot, and returns an owned output.
// Keeping both slots here also cleans up preparation/serialization failures.
struct Transaction final {
    AParcel* input = nullptr;
    AParcel* output = nullptr;
    Transaction() noexcept = default;
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    ~Transaction() noexcept {
        if (input) AParcel_delete(input);
        if (output) AParcel_delete(output);
    }
};

[[nodiscard]] Error remote_error(const AStatus* status) noexcept {
    const auto exception = AStatus_getExceptionCode(status);
    auto code = Code::platform_error();
    if (exception == EX_SECURITY) code = Code::permission_denied();
    else if (exception == EX_ILLEGAL_ARGUMENT) code = Code::invalid_argument();
    else if (exception == EX_ILLEGAL_STATE) code = Code::invalid_state();
    else if (exception == EX_UNSUPPORTED_OPERATION) code = Code::not_supported();
    const int native = exception == EX_TRANSACTION_FAILED ? AStatus_getStatus(status)
        : exception == EX_SERVICE_SPECIFIC ? AStatus_getServiceSpecificError(status) : exception;
    const char* message = AStatus_getMessage(status);
    return error(code, message && *message ? message : "finishActivity failed in the framework", native);
}

} // namespace

Status Window::redraw() const noexcept {
    if (auto valid = require_application_thread(state_); !valid) return valid;
    if (!state_->window_alive) {
        return std::unexpected(error(Code::invalid_state(), "Window.redraw requires a live activity window"));
    }
    if (state_->redraw_requested) return {};
    const std::uint64_t one = 1;
    ssize_t written;
    do { written = ::write(state_->wake_fd, &one, sizeof(one)); } while (written < 0 && errno == EINTR);
    if (written != sizeof(one) && !(written < 0 && errno == EAGAIN)) {
        return std::unexpected(error(Code::platform_error(), "Could not wake the application loop",
                                     written < 0 ? errno : EIO));
    }
    state_->redraw_requested = true;
    return {};
}

Status Context::finish() const noexcept {
    if (auto valid = require_application_thread(state_); !valid) return valid;
    if (!state_->activity_controller || !state_->activity_token || state_->finish_transaction == 0) {
        return std::unexpected(error(Code::invalid_state(), "Context.finish requires a launched activity"));
    }
    // The runtime associates the controller with its discovered Java descriptor
    // before publishing it. The transaction ID comes from pre-exec discovery.
    Transaction transaction;
    if (auto result = checked(AIBinder_prepareTransaction(state_->activity_controller, &transaction.input),
                              "finishActivity: prepareTransaction"); !result) return result;
    if (auto result = checked(AParcel_writeStrongBinder(transaction.input, state_->activity_token),
                              "finishActivity: activity token"); !result) return result;
    // Android 17 IActivityClientController.finishActivity(token, resultCode,
    // nullable result Intent, finishTask). The NDK owns the interface header.
    for (const auto value : {0, 0, 0}) {
        if (auto result = checked(AParcel_writeInt32(transaction.input, value),
                                  "finishActivity: arguments"); !result) return result;
    }
    if (auto result = checked(AIBinder_transact(state_->activity_controller, state_->finish_transaction,
                                               &transaction.input, &transaction.output, 0),
                              "finishActivity: transact"); !result) return result;
    if (!transaction.output) {
        return std::unexpected(error(Code::platform_error(), "finishActivity returned no reply", STATUS_UNEXPECTED_NULL));
    }
    AStatus* raw_status = nullptr;
    const auto read_status = AParcel_readStatusHeader(transaction.output, &raw_status);
    const std::unique_ptr<AStatus, decltype([](AStatus* value) noexcept { AStatus_delete(value); })> status(raw_status);
    if (auto result = checked(read_status, "finishActivity: status header"); !result) return result;
    if (!status) {
        return std::unexpected(error(Code::platform_error(), "finishActivity returned no status", STATUS_UNEXPECTED_NULL));
    }
    if (!AStatus_isOk(status.get())) return std::unexpected(remote_error(status.get()));
    bool accepted = false;
    if (auto result = checked(AParcel_readBool(transaction.output, &accepted),
                              "finishActivity: result"); !result) return result;
    if (!accepted) {
        return std::unexpected(error(Code::invalid_state(), "The framework rejected finishActivity"));
    }
    return {};
}

} // namespace jl::backend::android17
