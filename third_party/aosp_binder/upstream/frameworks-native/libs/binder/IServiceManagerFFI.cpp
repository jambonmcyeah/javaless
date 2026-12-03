/*
 * Copyright (C) 2024 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#define LOG_TAG "libbinder.IServiceManagerFFI"

#include <android/os/IServiceManager.h>

#include <aosp_binder/android17/kernel_service_manager.hpp>
#include <log/log.h>
#include <binder/IServiceManagerFFI.h>

namespace android::impl {
sp<android::os::IServiceManager>
getJavaServicemanagerImplPrivateDoNotUseExceptInTheOnePlaceItIsUsed() noexcept {
    auto manager = aosp_binder::android17::connect_kernel_service_manager();
    if (!manager) {
        ALOGE("Cannot connect to kernel service manager: status=%d", manager.error());
        return nullptr;
    }
    return *manager;
}

} // namespace android::impl
