#pragma once
#include <android/binder_ibinder.h>
extern "C" {
void AParcel_delete(AParcel*) noexcept;
binder_status_t AParcel_writeStrongBinder(AParcel*, AIBinder*) noexcept;
binder_status_t AParcel_writeInt32(AParcel*, std::int32_t) noexcept;
}
