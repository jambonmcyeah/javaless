#pragma once

#include <android/os/IServiceManager.h>
#include <utils/Errors.h>
#include <utils/StrongPointer.h>

#include <expected>

namespace aosp_binder::android17 {

// Obtain the generated Android 17 service-manager interface from the actual
// kernel Binder context object. No host delegate or RPC-accessor fallback is
// installed. A successful kernel ping is required; native transport failures
// retain their status. The caller configures the Binder thread pool when
// notifications are needed. Unexpected dependency exceptions are fatal here.
[[nodiscard]] std::expected<android::sp<android::os::IServiceManager>, android::status_t>
connect_kernel_service_manager() noexcept;

}  // namespace aosp_binder::android17
