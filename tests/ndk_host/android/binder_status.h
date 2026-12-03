/*
 * Copyright (C) 2018 The Android Open Source Project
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

#pragma once

// Host-test-only subset of the pinned NDK status declarations. See ../README.md.
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

typedef int32_t binder_status_t;
typedef int32_t binder_exception_t;
typedef struct AStatus AStatus;

enum {
    STATUS_OK = 0,
    STATUS_UNKNOWN_ERROR = (-2147483647 - 1),
    STATUS_NO_MEMORY = -ENOMEM,
    STATUS_INVALID_OPERATION = -ENOSYS,
    STATUS_BAD_VALUE = -EINVAL,
    STATUS_BAD_TYPE = STATUS_UNKNOWN_ERROR + 1,
    STATUS_NAME_NOT_FOUND = -ENOENT,
    STATUS_PERMISSION_DENIED = -EPERM,
    STATUS_NO_INIT = -ENODEV,
    STATUS_ALREADY_EXISTS = -EEXIST,
    STATUS_DEAD_OBJECT = -EPIPE,
    STATUS_FAILED_TRANSACTION = STATUS_UNKNOWN_ERROR + 2,
    STATUS_BAD_INDEX = -EOVERFLOW,
    STATUS_NOT_ENOUGH_DATA = -ENODATA,
    STATUS_WOULD_BLOCK = -EWOULDBLOCK,
    STATUS_TIMED_OUT = -ETIMEDOUT,
    STATUS_UNKNOWN_TRANSACTION = -EBADMSG,
    STATUS_FDS_NOT_ALLOWED = STATUS_UNKNOWN_ERROR + 7,
    STATUS_UNEXPECTED_NULL = STATUS_UNKNOWN_ERROR + 8,
};

#ifdef __cplusplus
#define JAVALESS_NDK_HOST_STATUS_NOEXCEPT noexcept
extern "C" {
#else
#define JAVALESS_NDK_HOST_STATUS_NOEXCEPT
#endif
AStatus* AStatus_newOk(void) JAVALESS_NDK_HOST_STATUS_NOEXCEPT;
AStatus* AStatus_fromExceptionCode(binder_exception_t) JAVALESS_NDK_HOST_STATUS_NOEXCEPT;
AStatus* AStatus_fromServiceSpecificError(int32_t) JAVALESS_NDK_HOST_STATUS_NOEXCEPT;
bool AStatus_isOk(const AStatus*) JAVALESS_NDK_HOST_STATUS_NOEXCEPT;
binder_exception_t AStatus_getExceptionCode(const AStatus*) JAVALESS_NDK_HOST_STATUS_NOEXCEPT;
int32_t AStatus_getServiceSpecificError(const AStatus*) JAVALESS_NDK_HOST_STATUS_NOEXCEPT;
binder_status_t AStatus_getStatus(const AStatus*) JAVALESS_NDK_HOST_STATUS_NOEXCEPT;
void AStatus_delete(AStatus*) JAVALESS_NDK_HOST_STATUS_NOEXCEPT;
#ifdef __cplusplus
}
#endif
#undef JAVALESS_NDK_HOST_STATUS_NOEXCEPT
