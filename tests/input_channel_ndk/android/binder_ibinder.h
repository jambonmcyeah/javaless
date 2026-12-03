#pragma once

// Test-only NDK include overlay. Binder identities and Parcel scalars come from
// ndk_stub; the PFD operation below is injected by input_channel_parcel_test.
// This tests ownership/rollback, not the Android PFD wire implementation.
#include <android/binder_parcel.h>

extern "C" binder_status_t AParcel_readParcelFileDescriptor(
    const AParcel* parcel, int* value) noexcept;
