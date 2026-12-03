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

// Selected and adapted NDK glue, pinned and documented in UPSTREAM.json.
// This distinct host AParcel owns a genuine vendored android::Parcel.
// It is never interposed over Android's libbinder_ndk or an incoming Binder Parcel.
#include <android/binder_parcel.h>
#include <android/binder_ibinder.h>

#include "parcel_test_support.hpp"

#include <binder/Parcel.h>
#include <binder/Binder.h>
#include <binder/ParcelFileDescriptor.h>
#include <binder/Status.h>
#include <utils/Unicode.h>

#include <atomic>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

using ::android::status_t;
using ::android::Parcel;

namespace {

std::atomic_size_t live_count{0};
std::atomic_size_t live_binder_count{0};

binder_status_t prune_status(status_t status) noexcept {
    switch (status) {
        case ::android::OK:
            return STATUS_OK;
        case ::android::NO_MEMORY:
            return STATUS_NO_MEMORY;
        case ::android::INVALID_OPERATION:
            return STATUS_INVALID_OPERATION;
        case ::android::BAD_VALUE:
            return STATUS_BAD_VALUE;
        case ::android::BAD_TYPE:
            return STATUS_BAD_TYPE;
        case ::android::NAME_NOT_FOUND:
            return STATUS_NAME_NOT_FOUND;
        case ::android::PERMISSION_DENIED:
            return STATUS_PERMISSION_DENIED;
        case ::android::NO_INIT:
            return STATUS_NO_INIT;
        case ::android::ALREADY_EXISTS:
            return STATUS_ALREADY_EXISTS;
        case ::android::DEAD_OBJECT:
            return STATUS_DEAD_OBJECT;
        case ::android::FAILED_TRANSACTION:
            return STATUS_FAILED_TRANSACTION;
        case ::android::BAD_INDEX:
            return STATUS_BAD_INDEX;
        case ::android::NOT_ENOUGH_DATA:
            return STATUS_NOT_ENOUGH_DATA;
        case ::android::WOULD_BLOCK:
            return STATUS_WOULD_BLOCK;
        case ::android::TIMED_OUT:
            return STATUS_TIMED_OUT;
        case ::android::UNKNOWN_TRANSACTION:
            return STATUS_UNKNOWN_TRANSACTION;
        case ::android::FDS_NOT_ALLOWED:
            return STATUS_FDS_NOT_ALLOWED;
        case ::android::UNEXPECTED_NULL:
            return STATUS_UNEXPECTED_NULL;
        case ::android::UNKNOWN_ERROR:
            return STATUS_UNKNOWN_ERROR;

        default:

            return STATUS_UNKNOWN_ERROR;
    }
}

} // namespace

struct AParcel {
    AParcel() noexcept { live_count.fetch_add(1, std::memory_order_relaxed); }
    ~AParcel() noexcept { live_count.fetch_sub(1, std::memory_order_relaxed); }
    AParcel(const AParcel&) = delete;
    AParcel& operator=(const AParcel&) = delete;

    [[nodiscard]] const android::Parcel* get() const noexcept { return &parcel; }
    [[nodiscard]] android::Parcel* get() noexcept { return &parcel; }

    android::Parcel parcel;
};

struct AIBinder {
    explicit AIBinder(android::sp<android::IBinder> value) noexcept : binder(std::move(value)) {
        live_binder_count.fetch_add(1, std::memory_order_relaxed);
    }
    ~AIBinder() noexcept { live_binder_count.fetch_sub(1, std::memory_order_relaxed); }
    std::atomic_size_t references{1};
    android::sp<android::IBinder> binder;
};

struct AStatus {
    explicit AStatus(android::binder::Status value) noexcept : status(std::move(value)) {}
    android::binder::Status status;
};

namespace testing::ndk_host {

std::size_t live_parcels() noexcept { return live_count.load(std::memory_order_relaxed); }
std::size_t live_binders() noexcept { return live_binder_count.load(std::memory_order_relaxed); }
AIBinder* create_binder() noexcept {
    return std::make_unique<AIBinder>(android::sp<android::BBinder>::make()).release();
}

} // namespace testing::ndk_host

void AIBinder_incStrong(AIBinder* binder) noexcept {
    if (binder) binder->references.fetch_add(1, std::memory_order_relaxed);
}

void AIBinder_decStrong(AIBinder* binder) noexcept {
    if (binder && binder->references.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        const std::unique_ptr<AIBinder> owner(binder);
    }
}

binder_status_t AParcel_writeStrongBinder(AParcel* parcel, AIBinder* binder) noexcept {
    return prune_status(parcel->get()->writeStrongBinder(binder ? binder->binder : nullptr));
}

binder_status_t AParcel_readStrongBinder(const AParcel* parcel, AIBinder** binder) noexcept {
    android::sp<android::IBinder> value;
    const auto status = parcel->get()->readNullableStrongBinder(&value);
    if (status != android::OK) return prune_status(status);
    *binder = value ? std::make_unique<AIBinder>(std::move(value)).release() : nullptr;
    return STATUS_OK;
}

binder_status_t AParcel_writeParcelFileDescriptor(AParcel* parcel, int descriptor) noexcept {
    if (descriptor < -1) return STATUS_UNKNOWN_ERROR;
    const auto status = parcel->get()->writeInt32(descriptor >= 0 ? 1 : 0);
    if (status != android::OK || descriptor < 0) return prune_status(status);
    return prune_status(parcel->get()->writeDupParcelFileDescriptor(descriptor));
}

binder_status_t AParcel_readParcelFileDescriptor(const AParcel* parcel, int* descriptor) noexcept {
    std::optional<android::os::ParcelFileDescriptor> value;
    const auto status = parcel->get()->readParcelable(&value);
    if (status != android::OK) return prune_status(status);
    *descriptor = value ? value->release().release() : -1;
    return STATUS_OK;
}

binder_status_t AParcel_writeStatusHeader(AParcel* parcel, const AStatus* status) noexcept {
    return prune_status(status->status.writeToParcel(parcel->get()));
}

binder_status_t AParcel_readStatusHeader(const AParcel* parcel, AStatus** output) noexcept {
    android::binder::Status status;
    const auto code = status.readFromParcel(*parcel->get());
    if (code != android::OK) return prune_status(code);
    *output = std::make_unique<AStatus>(std::move(status)).release();
    return STATUS_OK;
}

AStatus* AStatus_newOk() noexcept {
    return std::make_unique<AStatus>(android::binder::Status::ok()).release();
}

AStatus* AStatus_fromExceptionCode(binder_exception_t code) noexcept {
    return std::make_unique<AStatus>(android::binder::Status::fromExceptionCode(code)).release();
}

AStatus* AStatus_fromServiceSpecificError(std::int32_t code) noexcept {
    return std::make_unique<AStatus>(android::binder::Status::fromServiceSpecificError(code)).release();
}

bool AStatus_isOk(const AStatus* status) noexcept { return status->status.isOk(); }
binder_exception_t AStatus_getExceptionCode(const AStatus* status) noexcept { return status->status.exceptionCode(); }
std::int32_t AStatus_getServiceSpecificError(const AStatus* status) noexcept { return status->status.serviceSpecificErrorCode(); }
binder_status_t AStatus_getStatus(const AStatus* status) noexcept { return status->status.transactionError(); }
void AStatus_delete(AStatus* status) noexcept { const std::unique_ptr<AStatus> owner(status); }

void AParcel_delete(AParcel* parcel) noexcept {
    delete parcel;
}

binder_status_t AParcel_setDataPosition(const AParcel* parcel, int32_t position) noexcept {
    if (position < 0) {
        return STATUS_BAD_VALUE;
    }

    parcel->get()->setDataPosition(position);
    return STATUS_OK;
}

int32_t AParcel_getDataPosition(const AParcel* parcel) noexcept {
    return parcel->get()->dataPosition();
}

binder_status_t AParcel_writeString(AParcel* parcel, const char* string,
                                    int32_t length) noexcept {
    if (string == nullptr) {
        if (length != -1) {

            return STATUS_BAD_VALUE;
        }

        status_t err = parcel->get()->writeInt32(-1);
        return prune_status(err);
    }

    if (length < 0) {

        return STATUS_BAD_VALUE;
    }

    const uint8_t* str8 = (uint8_t*)string;
    const ssize_t len16 = utf8_to_utf16_length(str8, length);

    if (len16 < 0 || len16 >= std::numeric_limits<int32_t>::max()) {

        return STATUS_BAD_VALUE;
    }

    status_t err = parcel->get()->writeInt32(len16);
    if (err) {
        return prune_status(err);
    }

    void* str16 = parcel->get()->writeInplace((len16 + 1) * sizeof(char16_t));
    if (str16 == nullptr) {
        return STATUS_NO_MEMORY;
    }

    utf8_to_utf16(str8, length, (char16_t*)str16, (size_t)len16 + 1);

    return STATUS_OK;
}

binder_status_t AParcel_readString(const AParcel* parcel, void* stringData,
                                   AParcel_stringAllocator allocator) noexcept {
    size_t len16;
    const char16_t* str16 = parcel->get()->readString16Inplace(&len16);

    if (str16 == nullptr) {
        if (allocator(stringData, -1, nullptr)) {
            return STATUS_OK;
        }

        return STATUS_UNEXPECTED_NULL;
    }

    ssize_t len8;

    if (len16 == 0) {
        len8 = 1;
    } else {
        len8 = utf16_to_utf8_length(str16, len16) + 1;
    }

    if (len8 <= 0 || len8 > std::numeric_limits<int32_t>::max()) {

        return STATUS_BAD_VALUE;
    }

    char* str8;
    bool success = allocator(stringData, len8, &str8);

    if (!success || str8 == nullptr) {

        return STATUS_NO_MEMORY;
    }

    utf16_to_utf8(str16, len16, str8, len8);

    return STATUS_OK;
}

binder_status_t AParcel_writeInt32(AParcel* parcel, int32_t value) noexcept {
    status_t status = parcel->get()->writeInt32(value);
    return prune_status(status);
}

binder_status_t AParcel_writeUint32(AParcel* parcel, uint32_t value) noexcept {
    status_t status = parcel->get()->writeUint32(value);
    return prune_status(status);
}

binder_status_t AParcel_writeInt64(AParcel* parcel, int64_t value) noexcept {
    status_t status = parcel->get()->writeInt64(value);
    return prune_status(status);
}

binder_status_t AParcel_writeUint64(AParcel* parcel, uint64_t value) noexcept {
    status_t status = parcel->get()->writeUint64(value);
    return prune_status(status);
}

binder_status_t AParcel_writeFloat(AParcel* parcel, float value) noexcept {
    status_t status = parcel->get()->writeFloat(value);
    return prune_status(status);
}

binder_status_t AParcel_writeDouble(AParcel* parcel, double value) noexcept {
    status_t status = parcel->get()->writeDouble(value);
    return prune_status(status);
}

binder_status_t AParcel_writeBool(AParcel* parcel, bool value) noexcept {
    status_t status = parcel->get()->writeBool(value);
    return prune_status(status);
}

binder_status_t AParcel_writeChar(AParcel* parcel, char16_t value) noexcept {
    status_t status = parcel->get()->writeChar(value);
    return prune_status(status);
}

binder_status_t AParcel_writeByte(AParcel* parcel, int8_t value) noexcept {
    status_t status = parcel->get()->writeByte(value);
    return prune_status(status);
}

binder_status_t AParcel_readInt32(const AParcel* parcel, int32_t* value) noexcept {
    status_t status = parcel->get()->readInt32(value);
    return prune_status(status);
}

binder_status_t AParcel_readUint32(const AParcel* parcel, uint32_t* value) noexcept {
    status_t status = parcel->get()->readUint32(value);
    return prune_status(status);
}

binder_status_t AParcel_readInt64(const AParcel* parcel, int64_t* value) noexcept {
    status_t status = parcel->get()->readInt64(value);
    return prune_status(status);
}

binder_status_t AParcel_readUint64(const AParcel* parcel, uint64_t* value) noexcept {
    status_t status = parcel->get()->readUint64(value);
    return prune_status(status);
}

binder_status_t AParcel_readFloat(const AParcel* parcel, float* value) noexcept {
    status_t status = parcel->get()->readFloat(value);
    return prune_status(status);
}

binder_status_t AParcel_readDouble(const AParcel* parcel, double* value) noexcept {
    status_t status = parcel->get()->readDouble(value);
    return prune_status(status);
}

binder_status_t AParcel_readBool(const AParcel* parcel, bool* value) noexcept {
    status_t status = parcel->get()->readBool(value);
    return prune_status(status);
}

binder_status_t AParcel_readChar(const AParcel* parcel, char16_t* value) noexcept {
    status_t status = parcel->get()->readChar(value);
    return prune_status(status);
}

binder_status_t AParcel_readByte(const AParcel* parcel, int8_t* value) noexcept {
    status_t status = parcel->get()->readByte(value);
    return prune_status(status);
}

int32_t AParcel_getDataSize(const AParcel* parcel) noexcept {
    return parcel->get()->dataSize();
}

AParcel* AParcel_create() noexcept {
    return new AParcel;
}

binder_status_t AParcel_marshal(const AParcel* parcel, uint8_t* buffer,
                                size_t start, size_t len) noexcept {
    if (parcel->get()->objectsCount()) {
        return STATUS_INVALID_OPERATION;
    }
    // b/264739302 - getDataSize will return dataPos if it is greater than dataSize
    // which will cause crashes in memcpy at later point. Instead compare with
    // actual length of internal buffer
    int32_t dataSize = parcel->get()->dataBufferSize();
    if (len > static_cast<size_t>(dataSize) || start > static_cast<size_t>(dataSize) - len) {
        return STATUS_BAD_VALUE;
    }
    const uint8_t* internalBuffer = parcel->get()->data();
    if (internalBuffer == nullptr) {
        return STATUS_UNEXPECTED_NULL;
    }
    memcpy(buffer, internalBuffer + start, len);
    return STATUS_OK;
}

binder_status_t AParcel_unmarshal(AParcel* parcel, const uint8_t* buffer,
                                  size_t len) noexcept {
    status_t status = parcel->get()->setDataSize(len);
    if (status != ::android::OK) {
        return prune_status(status);
    }
    parcel->get()->setDataPosition(0);

    void* raw = parcel->get()->writeInplace(len);
    if (raw == nullptr) {
        return STATUS_NO_MEMORY;
    }
    memcpy(raw, buffer, len);
    return STATUS_OK;
}

namespace {

template<class T>
using ContiguousArrayAllocator = bool (*)(void*, int32_t, T**);

static binder_status_t WriteAndValidateArraySize(AParcel* parcel, bool isNullArray,
                                                 int32_t length) noexcept {
    // only -1 can be used to represent a null array
    if (length < -1) return STATUS_BAD_VALUE;

    if (!isNullArray && length < 0) {
        return STATUS_BAD_VALUE;
    }
    if (isNullArray && length > 0) {
        return STATUS_BAD_VALUE;
    }

    Parcel* rawParcel = parcel->get();

    status_t status = rawParcel->writeInt32(length);
    if (status != STATUS_OK) return prune_status(status);

    return STATUS_OK;
}

static binder_status_t ReadAndValidateArraySize(const AParcel* parcel,
                                                int32_t* length) noexcept {
    if (status_t status = parcel->get()->readInt32(length); status != STATUS_OK) {
        return prune_status(status);
    }

    if (*length < -1) return STATUS_BAD_VALUE;  // libbinder_ndk reserves these
    if (*length <= 0) return STATUS_OK;         // null
    if (static_cast<size_t>(*length) > parcel->get()->dataAvail()) {
        return STATUS_NO_MEMORY;
    }

    return STATUS_OK;
}

template <typename T>
binder_status_t WriteArray(AParcel* parcel, const T* array, int32_t length) noexcept {
    binder_status_t status = WriteAndValidateArraySize(parcel, array == nullptr, length);
    if (status != STATUS_OK) return status;
    if (length <= 0) return STATUS_OK;

    int32_t size = 0;
    if (__builtin_smul_overflow(sizeof(T), length, &size)) {
        return STATUS_NO_MEMORY;
    }

    void* const data = parcel->get()->writeInplace(size);
    if (data == nullptr) return STATUS_NO_MEMORY;

    memcpy(data, array, size);

    return STATUS_OK;
}

template <typename T>
binder_status_t ReadArray(const AParcel* parcel, void* arrayData,
                          ContiguousArrayAllocator<T> allocator) noexcept {
    const Parcel* rawParcel = parcel->get();

    int32_t length;
    if (binder_status_t status = ReadAndValidateArraySize(parcel, &length); status != STATUS_OK) {
        return status;
    }

    T* array;
    if (!allocator(arrayData, length, &array)) {
        if (length < 0) {
            return STATUS_UNEXPECTED_NULL;
        } else {
            return STATUS_NO_MEMORY;
        }
    }

    if (length <= 0) return STATUS_OK;
    if (array == nullptr) return STATUS_NO_MEMORY;

    int32_t size = 0;
    if (__builtin_smul_overflow(sizeof(T), length, &size)) {
        return STATUS_NO_MEMORY;
    }

    const void* data = rawParcel->readInplace(size);
    if (data == nullptr) {
        return STATUS_NO_MEMORY;
    }

    memcpy(array, data, size);

    return STATUS_OK;
}

} // namespace

binder_status_t AParcel_writeInt32Array(AParcel* parcel,
                                        const int32_t* arrayData, int32_t length) noexcept {
    return WriteArray<int32_t>(parcel, arrayData, length);
}

binder_status_t AParcel_readInt32Array(const AParcel* parcel, void* arrayData,
                                       AParcel_int32ArrayAllocator allocator) noexcept {
    return ReadArray<int32_t>(parcel, arrayData, allocator);
}

binder_status_t AParcel_writeInt64Array(AParcel* parcel,
                                        const int64_t* arrayData, int32_t length) noexcept {
    return WriteArray<int64_t>(parcel, arrayData, length);
}

binder_status_t AParcel_readInt64Array(const AParcel* parcel, void* arrayData,
                                       AParcel_int64ArrayAllocator allocator) noexcept {
    return ReadArray<int64_t>(parcel, arrayData, allocator);
}

binder_status_t AParcel_writeFloatArray(AParcel* parcel, const float* arrayData,
                                        int32_t length) noexcept {
    return WriteArray<float>(parcel, arrayData, length);
}

binder_status_t AParcel_readFloatArray(const AParcel* parcel, void* arrayData,
                                       AParcel_floatArrayAllocator allocator) noexcept {
    return ReadArray<float>(parcel, arrayData, allocator);
}

binder_status_t AParcel_writeDoubleArray(AParcel* parcel,
                                         const double* arrayData, int32_t length) noexcept {
    return WriteArray<double>(parcel, arrayData, length);
}

binder_status_t AParcel_readDoubleArray(const AParcel* parcel, void* arrayData,
                                        AParcel_doubleArrayAllocator allocator) noexcept {
    return ReadArray<double>(parcel, arrayData, allocator);
}

binder_status_t AParcel_writeByteArray(AParcel* parcel, const int8_t* arrayData,
                                       int32_t length) noexcept {
    return WriteArray<int8_t>(parcel, arrayData, length);
}

binder_status_t AParcel_readByteArray(const AParcel* parcel, void* arrayData,
                                      AParcel_byteArrayAllocator allocator) noexcept {
    return ReadArray<int8_t>(parcel, arrayData, allocator);
}

binder_status_t AParcel_writeStringArray(AParcel* parcel, const void* arrayData,
                                         int32_t length, AParcel_stringArrayElementGetter getter) noexcept {
    // we have no clue if arrayData represents a null object or not, we can only infer from length
    bool arrayIsNull = length < 0;
    binder_status_t status = WriteAndValidateArraySize(parcel, arrayIsNull, length);
    if (status != STATUS_OK) return status;
    if (length <= 0) return STATUS_OK;

    for (int32_t i = 0; i < length; i++) {
        int32_t elementLength = 0;
        const char* str = getter(arrayData, i, &elementLength);
        if (str == nullptr && elementLength != -1) return STATUS_BAD_VALUE;

        binder_status_t status = AParcel_writeString(parcel, str, elementLength);
        if (status != STATUS_OK) return status;
    }

    return STATUS_OK;
}
