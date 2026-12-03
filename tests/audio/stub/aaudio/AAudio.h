#pragma once

// Controlled host fixture for the subset of NDK 30 AAudio used by this slice.
// This is not an Android audio implementation. Production is separately compiled
// against the genuine API 37 headers; numerical constants mirror that header.
#include <cstdint>
#include <time.h>

using aaudio_result_t = std::int32_t;
using aaudio_stream_state_t = std::int32_t;
using aaudio_direction_t = std::int32_t;
using aaudio_format_t = std::int32_t;
using aaudio_sharing_mode_t = std::int32_t;
using aaudio_performance_mode_t = std::int32_t;
using aaudio_usage_t = std::int32_t;
using aaudio_content_type_t = std::int32_t;
using aaudio_input_preset_t = std::int32_t;
struct AAudioStreamStruct;
struct AAudioStreamBuilderStruct;
using AAudioStream = AAudioStreamStruct;
using AAudioStreamBuilder = AAudioStreamBuilderStruct;

inline constexpr std::int32_t AAUDIO_UNSPECIFIED = 0;
inline constexpr std::int32_t AAUDIO_OK = 0;
inline constexpr std::int32_t AAUDIO_ERROR_DISCONNECTED = -899;
inline constexpr std::int32_t AAUDIO_ERROR_ILLEGAL_ARGUMENT = -898;
inline constexpr std::int32_t AAUDIO_ERROR_INTERNAL = -896;
inline constexpr std::int32_t AAUDIO_ERROR_INVALID_STATE = -895;
inline constexpr std::int32_t AAUDIO_ERROR_INVALID_HANDLE = -892;
inline constexpr std::int32_t AAUDIO_ERROR_UNIMPLEMENTED = -890;
inline constexpr std::int32_t AAUDIO_ERROR_UNAVAILABLE = -889;
inline constexpr std::int32_t AAUDIO_ERROR_NO_FREE_HANDLES = -888;
inline constexpr std::int32_t AAUDIO_ERROR_NO_MEMORY = -887;
inline constexpr std::int32_t AAUDIO_ERROR_NULL = -886;
inline constexpr std::int32_t AAUDIO_ERROR_TIMEOUT = -885;
inline constexpr std::int32_t AAUDIO_ERROR_WOULD_BLOCK = -884;
inline constexpr std::int32_t AAUDIO_ERROR_INVALID_FORMAT = -883;
inline constexpr std::int32_t AAUDIO_ERROR_OUT_OF_RANGE = -882;
inline constexpr std::int32_t AAUDIO_ERROR_NO_SERVICE = -881;
inline constexpr std::int32_t AAUDIO_ERROR_INVALID_RATE = -880;
inline constexpr std::int32_t AAUDIO_DIRECTION_OUTPUT = 0;
inline constexpr std::int32_t AAUDIO_DIRECTION_INPUT = 1;
inline constexpr std::int32_t AAUDIO_FORMAT_UNSPECIFIED = 0;
inline constexpr std::int32_t AAUDIO_FORMAT_INVALID = -1;
inline constexpr std::int32_t AAUDIO_FORMAT_PCM_I16 = 1;
inline constexpr std::int32_t AAUDIO_FORMAT_PCM_FLOAT = 2;
inline constexpr std::int32_t AAUDIO_FORMAT_PCM_I24_PACKED = 3;
inline constexpr std::int32_t AAUDIO_FORMAT_PCM_I32 = 4;
inline constexpr std::int32_t AAUDIO_SHARING_MODE_EXCLUSIVE = 0;
inline constexpr std::int32_t AAUDIO_SHARING_MODE_SHARED = 1;
inline constexpr std::int32_t AAUDIO_PERFORMANCE_MODE_NONE = 10;
inline constexpr std::int32_t AAUDIO_PERFORMANCE_MODE_POWER_SAVING = 11;
inline constexpr std::int32_t AAUDIO_PERFORMANCE_MODE_LOW_LATENCY = 12;
inline constexpr std::int32_t AAUDIO_USAGE_MEDIA = 1;
inline constexpr std::int32_t AAUDIO_USAGE_GAME = 14;
inline constexpr std::int32_t AAUDIO_USAGE_VOICE_COMMUNICATION = 2;
inline constexpr std::int32_t AAUDIO_CONTENT_TYPE_SPEECH = 1;
inline constexpr std::int32_t AAUDIO_CONTENT_TYPE_MUSIC = 2;
inline constexpr std::int32_t AAUDIO_CONTENT_TYPE_MOVIE = 3;
inline constexpr std::int32_t AAUDIO_CONTENT_TYPE_SONIFICATION = 4;
inline constexpr std::int32_t AAUDIO_INPUT_PRESET_GENERIC = 1;
inline constexpr std::int32_t AAUDIO_INPUT_PRESET_CAMCORDER = 5;
inline constexpr std::int32_t AAUDIO_INPUT_PRESET_VOICE_RECOGNITION = 6;
inline constexpr std::int32_t AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION = 7;
inline constexpr std::int32_t AAUDIO_INPUT_PRESET_UNPROCESSED = 9;
inline constexpr std::int32_t AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE = 10;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_UNINITIALIZED = 0;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_UNKNOWN = 1;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_OPEN = 2;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_STARTING = 3;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_STARTED = 4;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_PAUSING = 5;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_PAUSED = 6;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_FLUSHING = 7;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_FLUSHED = 8;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_STOPPING = 9;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_STOPPED = 10;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_CLOSING = 11;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_CLOSED = 12;
inline constexpr std::int32_t AAUDIO_STREAM_STATE_DISCONNECTED = 13;

extern "C" {
aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder**) noexcept;
aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder*) noexcept;
aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder*, AAudioStream**) noexcept;
void AAudioStreamBuilder_setDirection(AAudioStreamBuilder*, std::int32_t) noexcept;
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder*, std::int32_t) noexcept;
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder*, std::int32_t) noexcept;
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder*, std::int32_t) noexcept;
void AAudioStreamBuilder_setUsage(AAudioStreamBuilder*, std::int32_t) noexcept;
void AAudioStreamBuilder_setContentType(AAudioStreamBuilder*, std::int32_t) noexcept;
void AAudioStreamBuilder_setInputPreset(AAudioStreamBuilder*, std::int32_t) noexcept;
void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder*, std::int32_t) noexcept;
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder*, std::int32_t) noexcept;
void AAudioStreamBuilder_setDeviceId(AAudioStreamBuilder*, std::int32_t) noexcept;
void AAudioStreamBuilder_setBufferCapacityInFrames(AAudioStreamBuilder*, std::int32_t) noexcept;
aaudio_result_t AAudioStream_close(AAudioStream*) noexcept;
aaudio_result_t AAudioStream_requestStart(AAudioStream*) noexcept;
aaudio_result_t AAudioStream_requestPause(AAudioStream*) noexcept;
aaudio_result_t AAudioStream_requestFlush(AAudioStream*) noexcept;
aaudio_result_t AAudioStream_requestStop(AAudioStream*) noexcept;
aaudio_result_t AAudioStream_read(AAudioStream*, void*, std::int32_t, std::int64_t) noexcept;
aaudio_result_t AAudioStream_write(AAudioStream*, const void*, std::int32_t, std::int64_t) noexcept;
aaudio_result_t AAudioStream_waitForStateChange(AAudioStream*, aaudio_stream_state_t,
    aaudio_stream_state_t*, std::int64_t) noexcept;
aaudio_result_t AAudioStream_getTimestamp(AAudioStream*, clockid_t, std::int64_t*, std::int64_t*) noexcept;
aaudio_result_t AAudioStream_setBufferSizeInFrames(AAudioStream*, std::int32_t) noexcept;
std::int32_t AAudioStream_getState(AAudioStream*) noexcept;
std::int32_t AAudioStream_getDirection(AAudioStream*) noexcept;
std::int32_t AAudioStream_getFormat(AAudioStream*) noexcept;
std::int32_t AAudioStream_getSharingMode(AAudioStream*) noexcept;
std::int32_t AAudioStream_getPerformanceMode(AAudioStream*) noexcept;
std::int32_t AAudioStream_getSampleRate(AAudioStream*) noexcept;
std::int32_t AAudioStream_getChannelCount(AAudioStream*) noexcept;
std::int32_t AAudioStream_getDeviceId(AAudioStream*) noexcept;
std::int32_t AAudioStream_getFramesPerBurst(AAudioStream*) noexcept;
std::int32_t AAudioStream_getBufferCapacityInFrames(AAudioStream*) noexcept;
std::int32_t AAudioStream_getBufferSizeInFrames(AAudioStream*) noexcept;
std::int32_t AAudioStream_getXRunCount(AAudioStream*) noexcept;
std::int64_t AAudioStream_getFramesRead(AAudioStream*) noexcept;
std::int64_t AAudioStream_getFramesWritten(AAudioStream*) noexcept;
}
