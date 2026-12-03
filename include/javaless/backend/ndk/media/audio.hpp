#pragma once

#include <javaless/backend/media/audio.hpp>

#include <aaudio/AAudio.h>

namespace jl::backend::ndk {

// Native constants and ownership views only. Configuration, buffer validation,
// public codes and error classification belong to the frontend.
struct Audio {
    class Stream;
    class StreamBuilder;

    static constexpr std::int32_t ok = AAUDIO_OK;
    static constexpr std::int32_t unspecified = AAUDIO_UNSPECIFIED;
    static constexpr std::int32_t format_unspecified = AAUDIO_FORMAT_UNSPECIFIED;
    static constexpr std::int32_t error_disconnected = AAUDIO_ERROR_DISCONNECTED;
    static constexpr std::int32_t error_illegal_argument = AAUDIO_ERROR_ILLEGAL_ARGUMENT;
    static constexpr std::int32_t error_null = AAUDIO_ERROR_NULL;
    static constexpr std::int32_t error_out_of_range = AAUDIO_ERROR_OUT_OF_RANGE;
    static constexpr std::int32_t error_invalid_state = AAUDIO_ERROR_INVALID_STATE;
    static constexpr std::int32_t error_invalid_handle = AAUDIO_ERROR_INVALID_HANDLE;
    static constexpr std::int32_t error_unimplemented = AAUDIO_ERROR_UNIMPLEMENTED;
    static constexpr std::int32_t error_invalid_format = AAUDIO_ERROR_INVALID_FORMAT;
    static constexpr std::int32_t error_invalid_rate = AAUDIO_ERROR_INVALID_RATE;
    static constexpr std::int32_t error_timeout = AAUDIO_ERROR_TIMEOUT;
    static constexpr std::int32_t error_unavailable = AAUDIO_ERROR_UNAVAILABLE;
    static constexpr std::int32_t error_no_free_handles = AAUDIO_ERROR_NO_FREE_HANDLES;
    static constexpr std::int32_t error_no_memory = AAUDIO_ERROR_NO_MEMORY;
    static constexpr std::int32_t error_would_block = AAUDIO_ERROR_WOULD_BLOCK;
    static constexpr std::int32_t error_no_service = AAUDIO_ERROR_NO_SERVICE;
    static constexpr std::int32_t direction_playback = AAUDIO_DIRECTION_OUTPUT;
    static constexpr std::int32_t direction_capture = AAUDIO_DIRECTION_INPUT;
    static constexpr std::int32_t format_i16 = AAUDIO_FORMAT_PCM_I16;
    static constexpr std::int32_t format_float = AAUDIO_FORMAT_PCM_FLOAT;
    static constexpr std::int32_t format_i24 = AAUDIO_FORMAT_PCM_I24_PACKED;
    static constexpr std::int32_t format_i32 = AAUDIO_FORMAT_PCM_I32;
    static constexpr std::int32_t sharing_shared = AAUDIO_SHARING_MODE_SHARED;
    static constexpr std::int32_t sharing_exclusive = AAUDIO_SHARING_MODE_EXCLUSIVE;
    static constexpr std::int32_t performance_none = AAUDIO_PERFORMANCE_MODE_NONE;
    static constexpr std::int32_t performance_power_saving = AAUDIO_PERFORMANCE_MODE_POWER_SAVING;
    static constexpr std::int32_t performance_low_latency = AAUDIO_PERFORMANCE_MODE_LOW_LATENCY;
    static constexpr std::int32_t usage_media = AAUDIO_USAGE_MEDIA;
    static constexpr std::int32_t usage_game = AAUDIO_USAGE_GAME;
    static constexpr std::int32_t usage_voice_communication = AAUDIO_USAGE_VOICE_COMMUNICATION;
    static constexpr std::int32_t content_speech = AAUDIO_CONTENT_TYPE_SPEECH;
    static constexpr std::int32_t content_music = AAUDIO_CONTENT_TYPE_MUSIC;
    static constexpr std::int32_t content_movie = AAUDIO_CONTENT_TYPE_MOVIE;
    static constexpr std::int32_t content_sonification = AAUDIO_CONTENT_TYPE_SONIFICATION;
    static constexpr std::int32_t preset_generic = AAUDIO_INPUT_PRESET_GENERIC;
    static constexpr std::int32_t preset_camcorder = AAUDIO_INPUT_PRESET_CAMCORDER;
    static constexpr std::int32_t preset_voice_recognition = AAUDIO_INPUT_PRESET_VOICE_RECOGNITION;
    static constexpr std::int32_t preset_voice_communication = AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION;
    static constexpr std::int32_t preset_unprocessed = AAUDIO_INPUT_PRESET_UNPROCESSED;
    static constexpr std::int32_t preset_voice_performance = AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE;
    static constexpr std::int32_t clock_monotonic = CLOCK_MONOTONIC;
    static constexpr std::int32_t clock_boottime = CLOCK_BOOTTIME;
    static constexpr std::int32_t state_uninitialized = AAUDIO_STREAM_STATE_UNINITIALIZED;
    static constexpr std::int32_t state_unknown = AAUDIO_STREAM_STATE_UNKNOWN;
    static constexpr std::int32_t state_open = AAUDIO_STREAM_STATE_OPEN;
    static constexpr std::int32_t state_starting = AAUDIO_STREAM_STATE_STARTING;
    static constexpr std::int32_t state_started = AAUDIO_STREAM_STATE_STARTED;
    static constexpr std::int32_t state_pausing = AAUDIO_STREAM_STATE_PAUSING;
    static constexpr std::int32_t state_paused = AAUDIO_STREAM_STATE_PAUSED;
    static constexpr std::int32_t state_flushing = AAUDIO_STREAM_STATE_FLUSHING;
    static constexpr std::int32_t state_flushed = AAUDIO_STREAM_STATE_FLUSHED;
    static constexpr std::int32_t state_stopping = AAUDIO_STREAM_STATE_STOPPING;
    static constexpr std::int32_t state_stopped = AAUDIO_STREAM_STATE_STOPPED;
    static constexpr std::int32_t state_closing = AAUDIO_STREAM_STATE_CLOSING;
    static constexpr std::int32_t state_closed = AAUDIO_STREAM_STATE_CLOSED;
    static constexpr std::int32_t state_disconnected = AAUDIO_STREAM_STATE_DISCONNECTED;
};

// Except valid(), close() and release(), native stream operations require a
// live view. They return native values/statuses without frontend policy.
class [[clang::trivial_abi]] Audio::Stream final {
public:
    Stream() noexcept = default;
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return stream_ != nullptr; }
    [[nodiscard, clang::always_inline]] AAudioStream* native_handle() const noexcept { return stream_; }
    [[nodiscard]] std::int32_t close() noexcept;
    void release() noexcept;
    [[nodiscard]] std::int32_t request_start() const noexcept;
    [[nodiscard]] std::int32_t request_pause() const noexcept;
    [[nodiscard]] std::int32_t request_flush() const noexcept;
    [[nodiscard]] std::int32_t request_stop() const noexcept;
    [[nodiscard]] std::int32_t read(void* buffer, std::int32_t frames, std::int64_t timeout_nanoseconds) const noexcept;
    [[nodiscard]] std::int32_t write(const void* buffer, std::int32_t frames, std::int64_t timeout_nanoseconds) const noexcept;
    [[nodiscard]] std::int32_t wait_for_state_change(std::int32_t input, std::int32_t& next,
                                                   std::int64_t timeout_nanoseconds) const noexcept;
    [[nodiscard]] std::int32_t get_timestamp(std::int32_t clock, std::int64_t& frame_position,
                                           std::int64_t& time_nanoseconds) const noexcept;
    [[nodiscard]] std::int32_t set_buffer_size_frames(std::int32_t frames) const noexcept;
    [[nodiscard]] std::int32_t state() const noexcept;
    [[nodiscard]] std::int32_t direction() const noexcept;
    [[nodiscard]] std::int32_t format() const noexcept;
    [[nodiscard]] std::int32_t sharing_mode() const noexcept;
    [[nodiscard]] std::int32_t performance_mode() const noexcept;
    [[nodiscard]] std::int32_t sample_rate() const noexcept;
    [[nodiscard]] std::int32_t channel_count() const noexcept;
    [[nodiscard]] std::int32_t device_id() const noexcept;
    [[nodiscard]] std::int32_t frames_per_burst() const noexcept;
    [[nodiscard]] std::int32_t buffer_capacity_frames() const noexcept;
    [[nodiscard]] std::int32_t buffer_size_frames() const noexcept;
    [[nodiscard]] std::int32_t xrun_count() const noexcept;
    [[nodiscard]] std::int64_t frames_read() const noexcept;
    [[nodiscard]] std::int64_t frames_written() const noexcept;

private:
    friend class StreamBuilder;
    explicit Stream(AAudioStream* stream) noexcept : stream_(stream) {}
    AAudioStream* stream_ = nullptr;
};

// Each setter is one native call. The frontend checks the complete requested
// configuration before applying it. Setters require a live builder view.
class [[clang::trivial_abi]] Audio::StreamBuilder final {
public:
    StreamBuilder() noexcept = default;
    [[nodiscard]] static std::expected<owned<StreamBuilder>, std::int32_t> create() noexcept;
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return builder_ != nullptr; }
    [[nodiscard, clang::always_inline]] AAudioStreamBuilder* native_handle() const noexcept { return builder_; }
    void release() noexcept;
    [[nodiscard]] std::expected<owned<Stream>, std::int32_t> open() const noexcept;
    void set_direction(std::int32_t value) const noexcept;
    void set_format(std::int32_t value) const noexcept;
    void set_sharing_mode(std::int32_t value) const noexcept;
    void set_performance_mode(std::int32_t value) const noexcept;
    void set_usage(std::int32_t value) const noexcept;
    void set_content_type(std::int32_t value) const noexcept;
    void set_input_preset(std::int32_t value) const noexcept;
    void set_sample_rate(std::int32_t value) const noexcept;
    void set_channel_count(std::int32_t value) const noexcept;
    void set_device_id(std::int32_t value) const noexcept;
    void set_buffer_capacity_frames(std::int32_t value) const noexcept;

private:
    explicit StreamBuilder(AAudioStreamBuilder* builder) noexcept : builder_(builder) {}
    AAudioStreamBuilder* builder_ = nullptr;
};

static_assert(media::Audio<Audio>);
static_assert(sizeof(Audio::StreamBuilder) == sizeof(AAudioStreamBuilder*));
static_assert(sizeof(Audio::Stream) == sizeof(AAudioStream*));

} // namespace jl::backend::ndk
