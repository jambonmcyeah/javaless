#pragma once

#include <cstdint>

using binder_status_t = std::int32_t;
using binder_exception_t = std::int32_t;
inline constexpr binder_status_t STATUS_OK = 0;
inline constexpr binder_status_t STATUS_PERMISSION_DENIED = -1;
inline constexpr binder_status_t STATUS_BAD_VALUE = -22;
inline constexpr binder_status_t STATUS_UNEXPECTED_NULL = (-2147483647 - 1) + 8;
inline constexpr binder_exception_t EX_NONE = 0;
inline constexpr binder_exception_t EX_SECURITY = -1;
inline constexpr binder_exception_t EX_ILLEGAL_ARGUMENT = -3;
inline constexpr binder_exception_t EX_ILLEGAL_STATE = -5;
inline constexpr binder_exception_t EX_UNSUPPORTED_OPERATION = -7;
inline constexpr binder_exception_t EX_SERVICE_SPECIFIC = -8;
inline constexpr binder_exception_t EX_TRANSACTION_FAILED = -129;
struct AStatus;

extern "C" {
bool AStatus_isOk(const AStatus*) noexcept;
binder_exception_t AStatus_getExceptionCode(const AStatus*) noexcept;
std::int32_t AStatus_getServiceSpecificError(const AStatus*) noexcept;
binder_status_t AStatus_getStatus(const AStatus*) noexcept;
const char* AStatus_getMessage(const AStatus*) noexcept;
void AStatus_delete(AStatus*) noexcept;
}
