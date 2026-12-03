#pragma once

#include <backend/contracts/media/audio.hpp>

#include <aaudio/AAudio.h>

namespace backend::ndk::media {

// Native-shaped ownership views and typed codes. Configuration, defaults,
// validation and contextual diagnostics belong to the frontend.
struct Audio {
    class Stream;
    class StreamBuilder;

    // This sentinel applies to numeric quantities, not categorical codes.
    static constexpr std::int32_t unspecified = AAUDIO_UNSPECIFIED;

    class [[clang::trivial_abi]] Direction final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Direction playback() noexcept {
            return Direction{AAUDIO_DIRECTION_OUTPUT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Direction capture() noexcept {
            return Direction{AAUDIO_DIRECTION_INPUT};
        }
        friend constexpr bool operator==(Direction, Direction) noexcept = default;

    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit constexpr Direction(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

    class [[clang::trivial_abi]] Format final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Format unspecified() noexcept {
            return Format{AAUDIO_FORMAT_UNSPECIFIED};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format invalid() noexcept {
            return Format{AAUDIO_FORMAT_INVALID};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format signed_i16() noexcept {
            return Format{AAUDIO_FORMAT_PCM_I16};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format float32() noexcept {
            return Format{AAUDIO_FORMAT_PCM_FLOAT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format packed_i24() noexcept {
            return Format{AAUDIO_FORMAT_PCM_I24_PACKED};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format signed_i32() noexcept {
            return Format{AAUDIO_FORMAT_PCM_I32};
        }
        friend constexpr bool operator==(Format, Format) noexcept = default;

    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit constexpr Format(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

    class [[clang::trivial_abi]] SharingMode final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr SharingMode shared() noexcept {
            return SharingMode{AAUDIO_SHARING_MODE_SHARED};
        }
        [[nodiscard, clang::always_inline]] static constexpr SharingMode exclusive() noexcept {
            return SharingMode{AAUDIO_SHARING_MODE_EXCLUSIVE};
        }
        friend constexpr bool operator==(SharingMode, SharingMode) noexcept = default;

    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit constexpr SharingMode(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

    class [[clang::trivial_abi]] PerformanceMode final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr PerformanceMode none() noexcept {
            return PerformanceMode{AAUDIO_PERFORMANCE_MODE_NONE};
        }
        [[nodiscard, clang::always_inline]] static constexpr PerformanceMode power_saving() noexcept {
            return PerformanceMode{AAUDIO_PERFORMANCE_MODE_POWER_SAVING};
        }
        [[nodiscard, clang::always_inline]] static constexpr PerformanceMode low_latency() noexcept {
            return PerformanceMode{AAUDIO_PERFORMANCE_MODE_LOW_LATENCY};
        }
        friend constexpr bool operator==(PerformanceMode, PerformanceMode) noexcept = default;

    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit constexpr PerformanceMode(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

    class [[clang::trivial_abi]] Usage final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Usage media() noexcept {
            return Usage{AAUDIO_USAGE_MEDIA};
        }
        [[nodiscard, clang::always_inline]] static constexpr Usage game() noexcept {
            return Usage{AAUDIO_USAGE_GAME};
        }
        [[nodiscard, clang::always_inline]] static constexpr Usage voice_communication() noexcept {
            return Usage{AAUDIO_USAGE_VOICE_COMMUNICATION};
        }
        friend constexpr bool operator==(Usage, Usage) noexcept = default;

    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit constexpr Usage(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

    class [[clang::trivial_abi]] ContentType final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr ContentType speech() noexcept {
            return ContentType{AAUDIO_CONTENT_TYPE_SPEECH};
        }
        [[nodiscard, clang::always_inline]] static constexpr ContentType music() noexcept {
            return ContentType{AAUDIO_CONTENT_TYPE_MUSIC};
        }
        [[nodiscard, clang::always_inline]] static constexpr ContentType movie() noexcept {
            return ContentType{AAUDIO_CONTENT_TYPE_MOVIE};
        }
        [[nodiscard, clang::always_inline]] static constexpr ContentType sonification() noexcept {
            return ContentType{AAUDIO_CONTENT_TYPE_SONIFICATION};
        }
        friend constexpr bool operator==(ContentType, ContentType) noexcept = default;

    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit constexpr ContentType(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

    class [[clang::trivial_abi]] InputPreset final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr InputPreset generic() noexcept {
            return InputPreset{AAUDIO_INPUT_PRESET_GENERIC};
        }
        [[nodiscard, clang::always_inline]] static constexpr InputPreset camcorder() noexcept {
            return InputPreset{AAUDIO_INPUT_PRESET_CAMCORDER};
        }
        [[nodiscard, clang::always_inline]] static constexpr InputPreset voice_recognition() noexcept {
            return InputPreset{AAUDIO_INPUT_PRESET_VOICE_RECOGNITION};
        }
        [[nodiscard, clang::always_inline]] static constexpr InputPreset voice_communication() noexcept {
            return InputPreset{AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION};
        }
        [[nodiscard, clang::always_inline]] static constexpr InputPreset unprocessed() noexcept {
            return InputPreset{AAUDIO_INPUT_PRESET_UNPROCESSED};
        }
        [[nodiscard, clang::always_inline]] static constexpr InputPreset voice_performance() noexcept {
            return InputPreset{AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE};
        }
        friend constexpr bool operator==(InputPreset, InputPreset) noexcept = default;

    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit constexpr InputPreset(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

    class [[clang::trivial_abi]] State final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr State uninitialized() noexcept {
            return State{AAUDIO_STREAM_STATE_UNINITIALIZED};
        }
        [[nodiscard, clang::always_inline]] static constexpr State unknown() noexcept {
            return State{AAUDIO_STREAM_STATE_UNKNOWN};
        }
        [[nodiscard, clang::always_inline]] static constexpr State open() noexcept {
            return State{AAUDIO_STREAM_STATE_OPEN};
        }
        [[nodiscard, clang::always_inline]] static constexpr State starting() noexcept {
            return State{AAUDIO_STREAM_STATE_STARTING};
        }
        [[nodiscard, clang::always_inline]] static constexpr State started() noexcept {
            return State{AAUDIO_STREAM_STATE_STARTED};
        }
        [[nodiscard, clang::always_inline]] static constexpr State pausing() noexcept {
            return State{AAUDIO_STREAM_STATE_PAUSING};
        }
        [[nodiscard, clang::always_inline]] static constexpr State paused() noexcept {
            return State{AAUDIO_STREAM_STATE_PAUSED};
        }
        [[nodiscard, clang::always_inline]] static constexpr State flushing() noexcept {
            return State{AAUDIO_STREAM_STATE_FLUSHING};
        }
        [[nodiscard, clang::always_inline]] static constexpr State flushed() noexcept {
            return State{AAUDIO_STREAM_STATE_FLUSHED};
        }
        [[nodiscard, clang::always_inline]] static constexpr State stopping() noexcept {
            return State{AAUDIO_STREAM_STATE_STOPPING};
        }
        [[nodiscard, clang::always_inline]] static constexpr State stopped() noexcept {
            return State{AAUDIO_STREAM_STATE_STOPPED};
        }
        [[nodiscard, clang::always_inline]] static constexpr State closing() noexcept {
            return State{AAUDIO_STREAM_STATE_CLOSING};
        }
        [[nodiscard, clang::always_inline]] static constexpr State closed() noexcept {
            return State{AAUDIO_STREAM_STATE_CLOSED};
        }
        [[nodiscard, clang::always_inline]] static constexpr State disconnected() noexcept {
            return State{AAUDIO_STREAM_STATE_DISCONNECTED};
        }
        friend constexpr bool operator==(State, State) noexcept = default;

    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit constexpr State(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

    class [[clang::trivial_abi]] Clock final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Clock monotonic() noexcept {
            return Clock{CLOCK_MONOTONIC};
        }
        [[nodiscard, clang::always_inline]] static constexpr Clock boottime() noexcept {
            return Clock{CLOCK_BOOTTIME};
        }
        friend constexpr bool operator==(Clock, Clock) noexcept = default;

    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit constexpr Clock(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

    class [[clang::trivial_abi]] Status final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Status ok() noexcept {
            return Status{AAUDIO_OK};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status disconnected() noexcept {
            return Status{AAUDIO_ERROR_DISCONNECTED};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status illegal_argument() noexcept {
            return Status{AAUDIO_ERROR_ILLEGAL_ARGUMENT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status internal() noexcept {
            return Status{AAUDIO_ERROR_INTERNAL};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_state() noexcept {
            return Status{AAUDIO_ERROR_INVALID_STATE};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_handle() noexcept {
            return Status{AAUDIO_ERROR_INVALID_HANDLE};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status unimplemented() noexcept {
            return Status{AAUDIO_ERROR_UNIMPLEMENTED};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status unavailable() noexcept {
            return Status{AAUDIO_ERROR_UNAVAILABLE};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status no_free_handles() noexcept {
            return Status{AAUDIO_ERROR_NO_FREE_HANDLES};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status no_memory() noexcept {
            return Status{AAUDIO_ERROR_NO_MEMORY};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status null_value() noexcept {
            return Status{AAUDIO_ERROR_NULL};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status timeout() noexcept {
            return Status{AAUDIO_ERROR_TIMEOUT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status would_block() noexcept {
            return Status{AAUDIO_ERROR_WOULD_BLOCK};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_format() noexcept {
            return Status{AAUDIO_ERROR_INVALID_FORMAT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status out_of_range() noexcept {
            return Status{AAUDIO_ERROR_OUT_OF_RANGE};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status no_service() noexcept {
            return Status{AAUDIO_ERROR_NO_SERVICE};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_rate() noexcept {
            return Status{AAUDIO_ERROR_INVALID_RATE};
        }
        // Diagnostic access preserves future native errors without an integer cast.
        [[nodiscard, clang::always_inline]] constexpr std::int32_t native_code() const noexcept { return value_; }
        friend constexpr bool operator==(Status, Status) noexcept = default;

    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit constexpr Status(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

};

// Except valid(), close() and release(), native stream operations require a
// live view. They return typed native values/statuses without frontend policy.
// Unknown values retain their identity; there is no public integer constructor.
class [[clang::trivial_abi]] Audio::Stream final {
public:
    Stream() noexcept = default;
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return stream_ != nullptr; }
    [[nodiscard, clang::always_inline]] AAudioStream* native_handle() const noexcept { return stream_; }
    [[nodiscard]] Status close() noexcept;
    void release() noexcept;
    [[nodiscard]] Status request_start() const noexcept;
    [[nodiscard]] Status request_pause() const noexcept;
    [[nodiscard]] Status request_flush() const noexcept;
    [[nodiscard]] Status request_stop() const noexcept;
    [[nodiscard]] std::expected<std::int32_t, Status> read(void* buffer, std::int32_t frames, std::int64_t timeout_nanoseconds) const noexcept;
    [[nodiscard]] std::expected<std::int32_t, Status> write(const void* buffer, std::int32_t frames, std::int64_t timeout_nanoseconds) const noexcept;
    [[nodiscard]] Status wait_for_state_change(State input, State& next,
                                                   std::int64_t timeout_nanoseconds) const noexcept;
    [[nodiscard]] Status get_timestamp(Clock clock, std::int64_t& frame_position,
                                           std::int64_t& time_nanoseconds) const noexcept;
    [[nodiscard]] std::expected<std::int32_t, Status> set_buffer_size_frames(std::int32_t frames) const noexcept;
    [[nodiscard]] State state() const noexcept;
    [[nodiscard]] Direction direction() const noexcept;
    [[nodiscard]] Format format() const noexcept;
    [[nodiscard]] SharingMode sharing_mode() const noexcept;
    [[nodiscard]] PerformanceMode performance_mode() const noexcept;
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
    [[nodiscard]] static std::expected<core::owned<StreamBuilder>, Status> create() noexcept;
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return builder_ != nullptr; }
    [[nodiscard, clang::always_inline]] AAudioStreamBuilder* native_handle() const noexcept { return builder_; }
    void release() noexcept;
    [[nodiscard]] std::expected<core::owned<Stream>, Status> open() const noexcept;
    void set_direction(Direction value) const noexcept;
    void set_format(Format value) const noexcept;
    void set_sharing_mode(SharingMode value) const noexcept;
    void set_performance_mode(PerformanceMode value) const noexcept;
    void set_usage(Usage value) const noexcept;
    void set_content_type(ContentType value) const noexcept;
    void set_input_preset(InputPreset value) const noexcept;
    void set_sample_rate(std::int32_t value) const noexcept;
    void set_channel_count(std::int32_t value) const noexcept;
    void set_device_id(std::int32_t value) const noexcept;
    void set_buffer_capacity_frames(std::int32_t value) const noexcept;

private:
    explicit StreamBuilder(AAudioStreamBuilder* builder) noexcept : builder_(builder) {}
    AAudioStreamBuilder* builder_ = nullptr;
};

static_assert(contracts::media::Audio::Component<Audio>);
static_assert(sizeof(Audio::StreamBuilder) == sizeof(AAudioStreamBuilder*));
static_assert(sizeof(Audio::Stream) == sizeof(AAudioStream*));

} // namespace backend::ndk::media
