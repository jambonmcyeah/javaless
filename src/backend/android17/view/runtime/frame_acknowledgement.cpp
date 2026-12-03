#include "backend/android17/view/runtime/frame_acknowledgement.hpp"

#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>

namespace backend::android17::view::detail {
namespace {

std::unexpected<core::semantic::Error<>> failure(binder_status_t status, const char* operation) noexcept {
    return std::unexpected(core::semantic::Error<>{core::semantic::ErrorCode::platform_error(), operation, status});
}

struct Parcels final {
    AParcel* input = nullptr;
    AParcel* output = nullptr;
    ~Parcels() noexcept {
        if (input) AParcel_delete(input);
        if (output) AParcel_delete(output);
    }
    Parcels() noexcept = default;
    Parcels(const Parcels&) = delete;
    Parcels& operator=(const Parcels&) = delete;
};

} // namespace

std::expected<void, core::semantic::Error<>> acknowledge_frame(
        AIBinder* session, AIBinder* window, std::uint32_t code, std::int32_t sequence) noexcept {
    if (!session || !window || code == 0) {
        return std::unexpected(core::semantic::Error<>{core::semantic::ErrorCode::invalid_state(),
            "Frame acknowledgement requires a live window and installed protocol"});
    }
    Parcels parcels;
    if (const auto status = AIBinder_prepareTransaction(session, &parcels.input); status != STATUS_OK) {
        return failure(status, "prepare finishDrawing transaction");
    }
    if (const auto status = AParcel_writeStrongBinder(parcels.input, window); status != STATUS_OK) {
        return failure(status, "write finishDrawing window token");
    }
    // Null postDrawTransaction presence, followed by the original sync sequence.
    if (const auto status = AParcel_writeInt32(parcels.input, 0); status != STATUS_OK) {
        return failure(status, "write finishDrawing transaction marker");
    }
    if (const auto status = AParcel_writeInt32(parcels.input, sequence); status != STATUS_OK) {
        return failure(status, "write finishDrawing sequence");
    }
    if (const auto status = AIBinder_transact(session, code, &parcels.input, &parcels.output, FLAG_ONEWAY);
            status != STATUS_OK) {
        return failure(status, "submit finishDrawing transaction");
    }
    return {};
}

} // namespace backend::android17::view::detail
