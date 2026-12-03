#include <aosp_binder/android17/kernel_service_manager.hpp>

#include <binder/IInterface.h>
#include <binder/ProcessState.h>

namespace aosp_binder::android17 {

std::expected<android::sp<android::os::IServiceManager>, android::status_t>
connect_kernel_service_manager() noexcept {
    // Preserve an explicitly selected driver, including a BinderFS device.
    auto process = android::ProcessState::selfOrNull();
    if (!process) process = android::ProcessState::selfIfKernelBinderEnabled();
    if (!process) return std::unexpected(android::NO_INIT);

    const auto context = process->getContextObject(nullptr);
    if (!context) return std::unexpected(android::DEAD_OBJECT);
    // ProcessState rejects DEAD_OBJECT from its initial handle-zero probe but
    // may still return a proxy after other transport failures. Confirm a real
    // successful transaction before publishing this connection to the caller.
    const auto status = context->pingBinder();
    if (status != android::OK) return std::unexpected(status);

    auto manager = android::interface_cast<android::os::IServiceManager>(context);
    if (!manager) return std::unexpected(android::BAD_TYPE);
    return manager;
}

}  // namespace aosp_binder::android17
