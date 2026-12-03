#pragma once

#include <android/binder_status.h>

struct AIBinder;
struct AParcel;

extern "C" {
void AParcel_delete(AParcel*) noexcept;
binder_status_t AParcel_writeStrongBinder(AParcel*, AIBinder*) noexcept;
binder_status_t AParcel_writeInt32(AParcel*, std::int32_t) noexcept;
binder_status_t AParcel_readStatusHeader(const AParcel*, AStatus**) noexcept;
binder_status_t AParcel_readBool(const AParcel*, bool*) noexcept;
}
