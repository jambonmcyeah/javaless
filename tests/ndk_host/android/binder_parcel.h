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

// A separate host test ABI, never a definition of a live Android AParcel.
#include <android/binder_status.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <uchar.h>

#ifdef __cplusplus
#define JAVALESS_NDK_HOST_NOEXCEPT noexcept
extern "C" {
#else
#define JAVALESS_NDK_HOST_NOEXCEPT
#endif

typedef struct AParcel AParcel;
typedef struct AIBinder AIBinder;
typedef bool (*AParcel_stringAllocator)(void* stringData, int32_t length, char** buffer);

AParcel* AParcel_create(void) JAVALESS_NDK_HOST_NOEXCEPT;
void AParcel_delete(AParcel* parcel) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_setDataPosition(const AParcel* parcel, int32_t position)
    JAVALESS_NDK_HOST_NOEXCEPT;
int32_t AParcel_getDataPosition(const AParcel* parcel) JAVALESS_NDK_HOST_NOEXCEPT;
int32_t AParcel_getDataSize(const AParcel* parcel) JAVALESS_NDK_HOST_NOEXCEPT;

binder_status_t AParcel_writeInt32(AParcel* parcel, int32_t value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeUint32(AParcel* parcel, uint32_t value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeInt64(AParcel* parcel, int64_t value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeUint64(AParcel* parcel, uint64_t value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeFloat(AParcel* parcel, float value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeDouble(AParcel* parcel, double value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeBool(AParcel* parcel, bool value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeChar(AParcel* parcel, char16_t value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeByte(AParcel* parcel, int8_t value) JAVALESS_NDK_HOST_NOEXCEPT;

binder_status_t AParcel_readInt32(const AParcel* parcel, int32_t* value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readUint32(const AParcel* parcel, uint32_t* value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readInt64(const AParcel* parcel, int64_t* value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readUint64(const AParcel* parcel, uint64_t* value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readFloat(const AParcel* parcel, float* value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readDouble(const AParcel* parcel, double* value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readBool(const AParcel* parcel, bool* value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readChar(const AParcel* parcel, char16_t* value) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readByte(const AParcel* parcel, int8_t* value) JAVALESS_NDK_HOST_NOEXCEPT;

binder_status_t AParcel_writeString(AParcel* parcel, const char* string, int32_t length)
    JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readString(const AParcel* parcel, void* stringData,
                                  AParcel_stringAllocator allocator) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_marshal(const AParcel* parcel, uint8_t* buffer, size_t start, size_t len)
    JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_unmarshal(AParcel* parcel, const uint8_t* buffer, size_t len)
    JAVALESS_NDK_HOST_NOEXCEPT;

typedef bool (*AParcel_int32ArrayAllocator)(void*, int32_t, int32_t**);
binder_status_t AParcel_readInt32Array(const AParcel*, void*, AParcel_int32ArrayAllocator)
    JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeInt32Array(AParcel*, const int32_t*, int32_t)
    JAVALESS_NDK_HOST_NOEXCEPT;
typedef bool (*AParcel_int64ArrayAllocator)(void*, int32_t, int64_t**);
binder_status_t AParcel_readInt64Array(const AParcel*, void*, AParcel_int64ArrayAllocator)
    JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeInt64Array(AParcel*, const int64_t*, int32_t)
    JAVALESS_NDK_HOST_NOEXCEPT;
typedef bool (*AParcel_floatArrayAllocator)(void*, int32_t, float**);
binder_status_t AParcel_readFloatArray(const AParcel*, void*, AParcel_floatArrayAllocator)
    JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeFloatArray(AParcel*, const float*, int32_t)
    JAVALESS_NDK_HOST_NOEXCEPT;
typedef bool (*AParcel_doubleArrayAllocator)(void*, int32_t, double**);
binder_status_t AParcel_readDoubleArray(const AParcel*, void*, AParcel_doubleArrayAllocator)
    JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeDoubleArray(AParcel*, const double*, int32_t)
    JAVALESS_NDK_HOST_NOEXCEPT;
typedef bool (*AParcel_byteArrayAllocator)(void*, int32_t, int8_t**);
binder_status_t AParcel_readByteArray(const AParcel*, void*, AParcel_byteArrayAllocator)
    JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeByteArray(AParcel*, const int8_t*, int32_t)
    JAVALESS_NDK_HOST_NOEXCEPT;
typedef const char* (*AParcel_stringArrayElementGetter)(const void*, size_t, int32_t*);
binder_status_t AParcel_writeStringArray(AParcel*, const void*, int32_t, AParcel_stringArrayElementGetter)
    JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeStrongBinder(AParcel*, AIBinder*) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readStrongBinder(const AParcel*, AIBinder**) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeParcelFileDescriptor(AParcel*, int) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readParcelFileDescriptor(const AParcel*, int*) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_writeStatusHeader(AParcel*, const AStatus*) JAVALESS_NDK_HOST_NOEXCEPT;
binder_status_t AParcel_readStatusHeader(const AParcel*, AStatus**) JAVALESS_NDK_HOST_NOEXCEPT;

#ifdef __cplusplus
}
#endif
#undef JAVALESS_NDK_HOST_NOEXCEPT
