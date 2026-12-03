#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#define JAVALESS_CODEC_NOEXCEPT noexcept
extern "C" {
#else
#define JAVALESS_CODEC_NOEXCEPT
#endif

/* Versioned C boundary for device-generated Android 17 codecs. No C++ object,
 * compiler state, or pre-exec address crosses this boundary. A call borrows one
 * AParcel and owns bounded decoded storage. Views expire on reset, failure, or
 * call destruction. A negative size of -1 denotes null; zero denotes empty.
 * Strings contain UTF-8 bytes, and their size excludes the terminating NUL. */
typedef struct javaless_codec_call javaless_codec_call;
typedef int32_t javaless_codec_status;
typedef struct AIBinder AIBinder;

/* schema_id is exactly 64 lowercase hexadecimal SHA-256 bytes, not a C string.
 * Each generated module exports one constant javaless_codec_v1_identity with
 * this layout. The loader validates it before resolving operation functions. */
typedef struct javaless_codec_identity {
    uint32_t abi_version;
    uint32_t record_size;
    char schema_id[64];
} javaless_codec_identity;

enum {
    JAVALESS_CODEC_ABI_VERSION = 1,
    JAVALESS_CODEC_OK = 0,
    JAVALESS_CODEC_INVALID_ARGUMENT = -1,
    JAVALESS_CODEC_PARCEL_ERROR = -2,
    JAVALESS_CODEC_LIMIT_EXCEEDED = -3,
    JAVALESS_CODEC_INVALID_VALUE = -4,
    JAVALESS_CODEC_UNSUPPORTED = -5,
    JAVALESS_CODEC_INVALID_ABI = -6,
    JAVALESS_CODEC_REMOTE_EXCEPTION = -7,
    JAVALESS_CODEC_RESOURCE_EXHAUSTED = -8
};

typedef struct javaless_codec_string { const char* data; int32_t size; } javaless_codec_string;
typedef struct javaless_codec_i8_array { const int8_t* data; int32_t size; } javaless_codec_i8_array;
typedef struct javaless_codec_i32_array { const int32_t* data; int32_t size; } javaless_codec_i32_array;
typedef struct javaless_codec_i64_array { const int64_t* data; int32_t size; } javaless_codec_i64_array;
typedef struct javaless_codec_f32_array { const float* data; int32_t size; } javaless_codec_f32_array;
typedef struct javaless_codec_f64_array { const double* data; int32_t size; } javaless_codec_f64_array;
typedef struct javaless_codec_string_array { const javaless_codec_string* data; int32_t size; } javaless_codec_string_array;

/* The first failure is sticky. Reset deliberately invalidates every previously
 * decoded view and releases acquired Binder references and file descriptors.
 * Failed writes can leave a partial Parcel; a failed read can advance its
 * cursor. Reset changes neither cursor nor data. Callers discard failed writes
 * or explicitly reposition; a failure never implies transactional rollback. */
javaless_codec_status javaless_codec_v1_reset(javaless_codec_call*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_status(const javaless_codec_call*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_fail(javaless_codec_call*, javaless_codec_status, uint32_t source_location) JAVALESS_CODEC_NOEXCEPT;
void javaless_codec_v1_location(javaless_codec_call*, uint32_t source_location) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_position(javaless_codec_call*, int32_t*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_seek(javaless_codec_call*, int32_t) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_remaining(javaless_codec_call*, int32_t*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_enter(javaless_codec_call*) JAVALESS_CODEC_NOEXCEPT;
void javaless_codec_v1_leave(javaless_codec_call*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_step(javaless_codec_call*) JAVALESS_CODEC_NOEXCEPT;
/* Allocate zero-initialized, call-owned output storage. Alignment must be a
 * power of two no greater than alignof(max_align_t); products are checked. */
javaless_codec_status javaless_codec_v1_allocate(javaless_codec_call*, uint64_t count, uint64_t element_size, uint32_t alignment, void**) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_check_count(javaless_codec_call*, int32_t count, uint32_t element_size) JAVALESS_CODEC_NOEXCEPT;

javaless_codec_status javaless_codec_v1_read_i8(javaless_codec_call*, int8_t*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_i8(javaless_codec_call*, int8_t) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_u16(javaless_codec_call*, uint16_t*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_u16(javaless_codec_call*, uint16_t) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_i32(javaless_codec_call*, int32_t*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_i32(javaless_codec_call*, int32_t) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_i64(javaless_codec_call*, int64_t*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_i64(javaless_codec_call*, int64_t) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_bool(javaless_codec_call*, uint8_t*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_bool(javaless_codec_call*, uint8_t) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_f32(javaless_codec_call*, float*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_f32(javaless_codec_call*, float) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_f64(javaless_codec_call*, double*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_f64(javaless_codec_call*, double) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_string(javaless_codec_call*, javaless_codec_string*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_string(javaless_codec_call*, const javaless_codec_string*) JAVALESS_CODEC_NOEXCEPT;
/* Copy a borrowed UTF-8 view into bounded call-owned storage without Parcel
 * I/O. Null and empty remain distinct; the nonempty result is NUL terminated.
 * Input and output may alias. On failure the output is unchanged, while the
 * normal sticky-failure rule invalidates every prior call-owned view. */
javaless_codec_status javaless_codec_v1_copy_string(javaless_codec_call*, const javaless_codec_string*, javaless_codec_string*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_string8(javaless_codec_call*, javaless_codec_string*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_string8(javaless_codec_call*, const javaless_codec_string*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_i8_array(javaless_codec_call*, javaless_codec_i8_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_i8_array(javaless_codec_call*, const javaless_codec_i8_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_i32_array(javaless_codec_call*, javaless_codec_i32_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_i32_array(javaless_codec_call*, const javaless_codec_i32_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_i64_array(javaless_codec_call*, javaless_codec_i64_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_i64_array(javaless_codec_call*, const javaless_codec_i64_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_f32_array(javaless_codec_call*, javaless_codec_f32_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_f32_array(javaless_codec_call*, const javaless_codec_f32_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_f64_array(javaless_codec_call*, javaless_codec_f64_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_f64_array(javaless_codec_call*, const javaless_codec_f64_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_string_array(javaless_codec_call*, javaless_codec_string_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_string_array(javaless_codec_call*, const javaless_codec_string_array*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_binder(javaless_codec_call*, AIBinder**) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_binder(javaless_codec_call*, AIBinder*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_parcel_fd(javaless_codec_call*, int32_t*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_parcel_fd(javaless_codec_call*, int32_t) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_read_status(javaless_codec_call*) JAVALESS_CODEC_NOEXCEPT;
javaless_codec_status javaless_codec_v1_write_status(javaless_codec_call*) JAVALESS_CODEC_NOEXCEPT;

#ifdef __cplusplus
}
#endif
#undef JAVALESS_CODEC_NOEXCEPT
