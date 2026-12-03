#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#define CODEC_NOEXCEPT noexcept
extern "C" {
#else
#define CODEC_NOEXCEPT
#endif

/* Stable frontend C boundary for device-generated Parcel codecs. No C++ object,
 * compiler state, or pre-exec address crosses this boundary. A call borrows one
 * frontend Parcel and owns bounded decoded storage. Views expire on reset, failure, or
 * call destruction. A negative size of -1 denotes null; zero denotes empty.
 * Strings contain UTF-8 bytes, and their size excludes the terminating NUL. */
typedef struct codec_call codec_call;
typedef int32_t codec_status;
typedef struct codec_binder codec_binder;

/* schema_id is exactly 64 lowercase hexadecimal SHA-256 bytes, not a C string.
 * Each generated module exports one constant codec_v1_identity with
 * this layout. The loader validates it before resolving operation functions. */
typedef struct codec_identity {
    uint32_t abi_version;
    uint32_t record_size;
    char schema_id[64];
} codec_identity;

enum {
    CODEC_ABI_VERSION = 1,
    CODEC_OK = 0,
    CODEC_INVALID_ARGUMENT = -1,
    CODEC_PARCEL_ERROR = -2,
    CODEC_LIMIT_EXCEEDED = -3,
    CODEC_INVALID_VALUE = -4,
    CODEC_UNSUPPORTED = -5,
    CODEC_INVALID_ABI = -6,
    CODEC_REMOTE_EXCEPTION = -7,
    CODEC_RESOURCE_EXHAUSTED = -8
};

typedef struct codec_string { const char* data; int32_t size; } codec_string;
typedef struct codec_i8_array { const int8_t* data; int32_t size; } codec_i8_array;
typedef struct codec_i32_array { const int32_t* data; int32_t size; } codec_i32_array;
typedef struct codec_i64_array { const int64_t* data; int32_t size; } codec_i64_array;
typedef struct codec_f32_array { const float* data; int32_t size; } codec_f32_array;
typedef struct codec_f64_array { const double* data; int32_t size; } codec_f64_array;
typedef struct codec_string_array { const codec_string* data; int32_t size; } codec_string_array;

/* The first failure is sticky. Reset deliberately invalidates every previously
 * decoded view and releases acquired Binder references and file descriptors.
 * Failed writes can leave a partial Parcel; a failed read can advance its
 * cursor. Reset changes neither cursor nor data. Callers discard failed writes
 * or explicitly reposition; a failure never implies transactional rollback. */
codec_status codec_v1_reset(codec_call*) CODEC_NOEXCEPT;
codec_status codec_v1_status(const codec_call*) CODEC_NOEXCEPT;
codec_status codec_v1_fail(codec_call*, codec_status, uint32_t source_location) CODEC_NOEXCEPT;
void codec_v1_location(codec_call*, uint32_t source_location) CODEC_NOEXCEPT;
codec_status codec_v1_position(codec_call*, int32_t*) CODEC_NOEXCEPT;
codec_status codec_v1_seek(codec_call*, int32_t) CODEC_NOEXCEPT;
codec_status codec_v1_remaining(codec_call*, int32_t*) CODEC_NOEXCEPT;
codec_status codec_v1_enter(codec_call*) CODEC_NOEXCEPT;
void codec_v1_leave(codec_call*) CODEC_NOEXCEPT;
codec_status codec_v1_step(codec_call*) CODEC_NOEXCEPT;
/* Allocate zero-initialized, call-owned output storage. Alignment must be a
 * power of two no greater than alignof(max_align_t); products are checked. */
codec_status codec_v1_allocate(codec_call*, uint64_t count, uint64_t element_size, uint32_t alignment, void**) CODEC_NOEXCEPT;
codec_status codec_v1_check_count(codec_call*, int32_t count, uint32_t element_size) CODEC_NOEXCEPT;

codec_status codec_v1_read_i8(codec_call*, int8_t*) CODEC_NOEXCEPT;
codec_status codec_v1_write_i8(codec_call*, int8_t) CODEC_NOEXCEPT;
codec_status codec_v1_read_u16(codec_call*, uint16_t*) CODEC_NOEXCEPT;
codec_status codec_v1_write_u16(codec_call*, uint16_t) CODEC_NOEXCEPT;
codec_status codec_v1_read_i32(codec_call*, int32_t*) CODEC_NOEXCEPT;
codec_status codec_v1_write_i32(codec_call*, int32_t) CODEC_NOEXCEPT;
codec_status codec_v1_read_i64(codec_call*, int64_t*) CODEC_NOEXCEPT;
codec_status codec_v1_write_i64(codec_call*, int64_t) CODEC_NOEXCEPT;
codec_status codec_v1_read_bool(codec_call*, uint8_t*) CODEC_NOEXCEPT;
codec_status codec_v1_write_bool(codec_call*, uint8_t) CODEC_NOEXCEPT;
codec_status codec_v1_read_f32(codec_call*, float*) CODEC_NOEXCEPT;
codec_status codec_v1_write_f32(codec_call*, float) CODEC_NOEXCEPT;
codec_status codec_v1_read_f64(codec_call*, double*) CODEC_NOEXCEPT;
codec_status codec_v1_write_f64(codec_call*, double) CODEC_NOEXCEPT;
codec_status codec_v1_read_string(codec_call*, codec_string*) CODEC_NOEXCEPT;
codec_status codec_v1_write_string(codec_call*, const codec_string*) CODEC_NOEXCEPT;
/* Copy a borrowed UTF-8 view into bounded call-owned storage without Parcel
 * I/O. Null and empty remain distinct; the nonempty result is NUL terminated.
 * Input and output may alias. On failure the output is unchanged, while the
 * normal sticky-failure rule invalidates every prior call-owned view. */
codec_status codec_v1_copy_string(codec_call*, const codec_string*, codec_string*) CODEC_NOEXCEPT;
/* String8 is explicit AOSP wire adaptation: signed byte length, NUL, 4-byte
 * padding and little-endian word packing. It is not a public NDK String8 API.
 * The generation profile must establish compatible wire evidence before using
 * it; the current oracle is pinned Android 17 AOSP, not every Android version. */
codec_status codec_v1_read_string8(codec_call*, codec_string*) CODEC_NOEXCEPT;
codec_status codec_v1_write_string8(codec_call*, const codec_string*) CODEC_NOEXCEPT;
codec_status codec_v1_read_i8_array(codec_call*, codec_i8_array*) CODEC_NOEXCEPT;
codec_status codec_v1_write_i8_array(codec_call*, const codec_i8_array*) CODEC_NOEXCEPT;
codec_status codec_v1_read_i32_array(codec_call*, codec_i32_array*) CODEC_NOEXCEPT;
codec_status codec_v1_write_i32_array(codec_call*, const codec_i32_array*) CODEC_NOEXCEPT;
codec_status codec_v1_read_i64_array(codec_call*, codec_i64_array*) CODEC_NOEXCEPT;
codec_status codec_v1_write_i64_array(codec_call*, const codec_i64_array*) CODEC_NOEXCEPT;
codec_status codec_v1_read_f32_array(codec_call*, codec_f32_array*) CODEC_NOEXCEPT;
codec_status codec_v1_write_f32_array(codec_call*, const codec_f32_array*) CODEC_NOEXCEPT;
codec_status codec_v1_read_f64_array(codec_call*, codec_f64_array*) CODEC_NOEXCEPT;
codec_status codec_v1_write_f64_array(codec_call*, const codec_f64_array*) CODEC_NOEXCEPT;
codec_status codec_v1_read_string_array(codec_call*, codec_string_array*) CODEC_NOEXCEPT;
codec_status codec_v1_write_string_array(codec_call*, const codec_string_array*) CODEC_NOEXCEPT;
/* Opaque Binder identities belong to the producing call. Keep that owner alive
 * while writing a handle to another call. Null is represented by a null handle.
 * Handles never expose a platform object, and expire on reset/failure/release. */
codec_status codec_v1_read_binder(codec_call*, codec_binder**) CODEC_NOEXCEPT;
codec_status codec_v1_write_binder(codec_call*, codec_binder*) CODEC_NOEXCEPT;
codec_status codec_v1_read_parcel_fd(codec_call*, int32_t*) CODEC_NOEXCEPT;
codec_status codec_v1_write_parcel_fd(codec_call*, int32_t) CODEC_NOEXCEPT;
codec_status codec_v1_read_status(codec_call*) CODEC_NOEXCEPT;
codec_status codec_v1_write_status(codec_call*) CODEC_NOEXCEPT;

#ifdef __cplusplus
}
#endif
#undef CODEC_NOEXCEPT
