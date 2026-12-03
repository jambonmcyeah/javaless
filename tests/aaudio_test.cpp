#include <sdk/media/audio.hpp>
#include <backend/contracts/value_types.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <type_traits>
#include <tuple>
#include <utility>
#include <sys/wait.h>
#include <unistd.h>

struct AAudioStreamBuilderStruct {
    bool live = false;
    std::int32_t direction = AAUDIO_DIRECTION_OUTPUT;
    std::int32_t format = AAUDIO_FORMAT_UNSPECIFIED;
    std::int32_t sharing = AAUDIO_SHARING_MODE_SHARED;
    std::int32_t performance = AAUDIO_PERFORMANCE_MODE_NONE;
    std::int32_t usage = AAUDIO_USAGE_MEDIA;
    std::int32_t content = AAUDIO_CONTENT_TYPE_MUSIC;
    std::int32_t preset = AAUDIO_INPUT_PRESET_GENERIC;
    std::int32_t rate = 0;
    std::int32_t channels = 0;
    std::int32_t device = 0;
    std::int32_t capacity = 0;
};
struct AAudioStreamStruct {
    bool live = false;
    std::int32_t direction = AAUDIO_DIRECTION_OUTPUT;
    std::int32_t format = AAUDIO_FORMAT_PCM_FLOAT;
    std::int32_t sharing = AAUDIO_SHARING_MODE_SHARED;
    std::int32_t performance = AAUDIO_PERFORMANCE_MODE_NONE;
    std::int32_t rate = 48000;
    std::int32_t channels = 2;
    std::int32_t device = 19;
    std::int32_t capacity = 192;
    std::int32_t size = 128;
    std::int32_t burst = 64;
    std::int32_t xruns = 7;
    std::int32_t state = AAUDIO_STREAM_STATE_OPEN;
    std::int64_t read_frames = 0;
    std::int64_t written_frames = 0;
};

namespace fixture {
std::array<AAudioStreamBuilder, 8> builders;
std::array<AAudioStream, 8> streams;
struct Control {
    int creates = 0;
    int deletes = 0;
    int opens = 0;
    int closes = 0;
    int close_attempts = 0;
    int setters = 0;
    int reads = 0;
    int writes = 0;
    int waits = 0;
    int timestamps = 0;
    int controls = 0;
    int sizes = 0;
    std::int32_t create_result = AAUDIO_OK;
    std::int32_t delete_result = AAUDIO_OK;
    std::int32_t open_result = AAUDIO_OK;
    std::int32_t close_result = AAUDIO_OK;
    std::int32_t io_result = -1; // -1 means transfer the entire requested count.
    std::int32_t request_result = AAUDIO_OK;
    std::int32_t wait_result = AAUDIO_OK;
    std::int32_t next_state = AAUDIO_STREAM_STATE_STARTED;
    std::int32_t timestamp_result = AAUDIO_OK;
    std::int32_t size_result = -1;
    std::int32_t forced_format = -1;
    std::int32_t forced_performance = -1;
    std::int32_t forced_rate = -1;
    std::int32_t forced_channels = -1;
    bool create_null_success = false;
    bool open_null_success = false;
    std::int32_t last_wait_input = -1;
    std::int32_t last_frames = -1;
    std::int64_t last_timeout = -1;
    clockid_t last_clock = static_cast<clockid_t>(-1);
    std::array<std::byte, 256> written{};
} control;
int checks = 0;
int failures = 0;

bool check(bool condition, const char* label) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", label);
    }
    return condition;
}
void require_native(bool condition) noexcept {
    if (!condition) std::abort();
}
void reset() noexcept {
    for (const auto& builder : builders) require_native(!builder.live);
    for (const auto& stream : streams) require_native(!stream.live);
    builders = {};
    streams = {};
    control = {};
}
std::size_t sample_bytes(std::int32_t format) noexcept {
    if (format == AAUDIO_FORMAT_PCM_I16) return 2;
    if (format == AAUDIO_FORMAT_PCM_I24_PACKED) return 3;
    return 4;
}

AAudioStreamBuilder* live_builder() noexcept {
    for (auto& builder : builders) if (builder.live) return &builder;
    std::abort();
}
AAudioStream* live_stream() noexcept {
    for (auto& stream : streams) if (stream.live) return &stream;
    std::abort();
}
} // namespace fixture

extern "C" {
aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder** output) noexcept {
    ++fixture::control.creates;
    if (fixture::control.create_result != AAUDIO_OK) return fixture::control.create_result;
    if (fixture::control.create_null_success) { *output = nullptr; return AAUDIO_OK; }
    for (auto& builder : fixture::builders) {
        if (!builder.live) {
            builder = {};
            builder.live = true;
            *output = &builder;
            return AAUDIO_OK;
        }
    }
    return AAUDIO_ERROR_NO_FREE_HANDLES;
}
aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder* builder) noexcept {
    fixture::require_native(builder && builder->live);
    if (fixture::control.delete_result != AAUDIO_OK) return fixture::control.delete_result;
    ++fixture::control.deletes;
    builder->live = false;
    return AAUDIO_OK;
}
aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder* builder, AAudioStream** output) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.opens;
    if (fixture::control.open_result != AAUDIO_OK) { *output = nullptr; return fixture::control.open_result; }
    if (fixture::control.open_null_success) { *output = nullptr; return AAUDIO_OK; }
    for (auto& stream : fixture::streams) {
        if (!stream.live) {
            stream = {};
            stream.live = true;
            stream.direction = builder->direction;
            stream.format = builder->format == AAUDIO_FORMAT_UNSPECIFIED ? AAUDIO_FORMAT_PCM_FLOAT : builder->format;
            if (fixture::control.forced_format != -1) stream.format = fixture::control.forced_format;
            stream.performance = builder->performance;
            if (fixture::control.forced_performance != -1) stream.performance = fixture::control.forced_performance;
            stream.rate = builder->rate ? builder->rate : 48000;
            stream.channels = builder->channels ? builder->channels : 2;
            if (fixture::control.forced_rate != -1) stream.rate = fixture::control.forced_rate;
            if (fixture::control.forced_channels != -1) stream.channels = fixture::control.forced_channels;
            // Deliberate native fallbacks: requested IDs/sharing/capacity are not promises.
            stream.sharing = AAUDIO_SHARING_MODE_SHARED;
            stream.device = 19;
            stream.capacity = 192;
            *output = &stream;
            return AAUDIO_OK;
        }
    }
    return AAUDIO_ERROR_NO_FREE_HANDLES;
}
void AAudioStreamBuilder_setDirection(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->direction = value;
}
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->format = value;
}
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->sharing = value;
}
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->performance = value;
}
void AAudioStreamBuilder_setUsage(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->usage = value;
}
void AAudioStreamBuilder_setContentType(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->content = value;
}
void AAudioStreamBuilder_setInputPreset(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->preset = value;
}
void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->rate = value;
}
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->channels = value;
}
void AAudioStreamBuilder_setDeviceId(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->device = value;
}
void AAudioStreamBuilder_setBufferCapacityInFrames(AAudioStreamBuilder* builder, std::int32_t value) noexcept {
    fixture::require_native(builder && builder->live);
    ++fixture::control.setters;
    builder->capacity = value;
}
aaudio_result_t AAudioStream_close(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    ++fixture::control.close_attempts;
    if (fixture::control.close_result != AAUDIO_OK) return fixture::control.close_result;
    ++fixture::control.closes;
    stream->live = false;
    return AAUDIO_OK;
}
aaudio_result_t AAudioStream_requestStart(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    ++fixture::control.controls;
    if (fixture::control.request_result != AAUDIO_OK) return fixture::control.request_result;
    stream->state = AAUDIO_STREAM_STATE_STARTING;
    return AAUDIO_OK;
}
aaudio_result_t AAudioStream_requestPause(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    ++fixture::control.controls;
    if (stream->direction == AAUDIO_DIRECTION_INPUT) return AAUDIO_ERROR_UNIMPLEMENTED;
    if (fixture::control.request_result != AAUDIO_OK) return fixture::control.request_result;
    stream->state = AAUDIO_STREAM_STATE_PAUSING;
    return AAUDIO_OK;
}
aaudio_result_t AAudioStream_requestFlush(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    ++fixture::control.controls;
    if (stream->direction == AAUDIO_DIRECTION_INPUT) return AAUDIO_ERROR_UNIMPLEMENTED;
    if (fixture::control.request_result != AAUDIO_OK) return fixture::control.request_result;
    stream->state = AAUDIO_STREAM_STATE_FLUSHING;
    return AAUDIO_OK;
}
aaudio_result_t AAudioStream_requestStop(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    ++fixture::control.controls;
    if (fixture::control.request_result != AAUDIO_OK) return fixture::control.request_result;
    stream->state = AAUDIO_STREAM_STATE_STOPPING;
    return AAUDIO_OK;
}
aaudio_result_t AAudioStream_read(AAudioStream* stream, void* buffer,
        std::int32_t frames, std::int64_t timeout) noexcept {
    fixture::require_native(stream && stream->live && buffer && stream->direction == AAUDIO_DIRECTION_INPUT);
    ++fixture::control.reads;
    fixture::control.last_frames = frames;
    fixture::control.last_timeout = timeout;
    const auto result = fixture::control.io_result == -1 ? frames : fixture::control.io_result;
    if (result >= 0 && result <= frames) {
        std::memset(buffer, 0x5a, static_cast<std::size_t>(result) * static_cast<std::size_t>(stream->channels) * fixture::sample_bytes(stream->format));
        stream->read_frames += result;
    }
    return result;
}
aaudio_result_t AAudioStream_write(AAudioStream* stream, const void* buffer,
        std::int32_t frames, std::int64_t timeout) noexcept {
    fixture::require_native(stream && stream->live && buffer && stream->direction == AAUDIO_DIRECTION_OUTPUT);
    ++fixture::control.writes;
    fixture::control.last_frames = frames;
    fixture::control.last_timeout = timeout;
    const auto result = fixture::control.io_result == -1 ? frames : fixture::control.io_result;
    if (result >= 0 && result <= frames) {
        const auto size = static_cast<std::size_t>(result) * static_cast<std::size_t>(stream->channels) * fixture::sample_bytes(stream->format);
        fixture::require_native(size <= fixture::control.written.size());
        std::memcpy(fixture::control.written.data(), buffer, size);
        stream->written_frames += result;
    }
    return result;
}
aaudio_result_t AAudioStream_waitForStateChange(AAudioStream* stream, aaudio_stream_state_t input,
        aaudio_stream_state_t* output, std::int64_t timeout) noexcept {
    fixture::require_native(stream && stream->live && output);
    ++fixture::control.waits;
    fixture::control.last_wait_input = input;
    fixture::control.last_timeout = timeout;
    *output = fixture::control.next_state;
    stream->state = *output;
    return fixture::control.wait_result;
}
aaudio_result_t AAudioStream_getTimestamp(AAudioStream* stream, clockid_t clock,
        std::int64_t* position, std::int64_t* time) noexcept {
    fixture::require_native(stream && stream->live && position && time);
    ++fixture::control.timestamps;
    fixture::control.last_clock = clock;
    if (fixture::control.timestamp_result != AAUDIO_OK) return fixture::control.timestamp_result;
    if (stream->state != AAUDIO_STREAM_STATE_STARTED) return AAUDIO_ERROR_INVALID_STATE;
    *position = 1234;
    *time = 987654321;
    return AAUDIO_OK;
}
aaudio_result_t AAudioStream_setBufferSizeInFrames(AAudioStream* stream, std::int32_t frames) noexcept {
    fixture::require_native(stream && stream->live);
    ++fixture::control.sizes;
    const auto result = fixture::control.size_result == -1 ? std::min(frames, stream->capacity) : fixture::control.size_result;
    if (result >= 0) stream->size = result;
    return result;
}
std::int32_t AAudioStream_getState(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->state;
}
std::int32_t AAudioStream_getDirection(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->direction;
}
std::int32_t AAudioStream_getFormat(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->format;
}
std::int32_t AAudioStream_getSharingMode(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->sharing;
}
std::int32_t AAudioStream_getPerformanceMode(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->performance;
}
std::int32_t AAudioStream_getSampleRate(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->rate;
}
std::int32_t AAudioStream_getChannelCount(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->channels;
}
std::int32_t AAudioStream_getDeviceId(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->device;
}
std::int32_t AAudioStream_getFramesPerBurst(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->burst;
}
std::int32_t AAudioStream_getBufferCapacityInFrames(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->capacity;
}
std::int32_t AAudioStream_getBufferSizeInFrames(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->size;
}
std::int32_t AAudioStream_getXRunCount(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->xruns;
}
std::int64_t AAudioStream_getFramesRead(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->read_frames;
}
std::int64_t AAudioStream_getFramesWritten(AAudioStream* stream) noexcept {
    fixture::require_native(stream && stream->live);
    return stream->written_frames;
}
}

namespace tests {
using namespace std::chrono_literals;
using fixture::check;
using fixture::control;
namespace types = backend::contracts::media::Audio;
using NativeAudio = backend::ndk::media::Audio;
using NativeBuilder = NativeAudio::StreamBuilder;
using NativeStream = NativeAudio::Stream;
using Audio = sdk::media::Audio<>;
using FrontBuilder = Audio::StreamBuilder;
using FrontStream = Audio::Stream;
using Code = NativeAudio::Status;
using Config = Audio::Configuration;

struct MissingProvider {};
// Declaration-only fixtures check typed native calls independently of frontend policy.
struct BuilderShape {
    NativeBuilder view;
    void release() noexcept;
    bool valid() const noexcept;
    static std::expected<core::owned<BuilderShape>, NativeAudio::Status> create() noexcept;
    std::expected<core::owned<NativeStream>, NativeAudio::Status> open() const noexcept;
    void set_direction(NativeAudio::Direction) const noexcept;
    void set_format(NativeAudio::Format) const noexcept;
    void set_sharing_mode(NativeAudio::SharingMode) const noexcept;
    void set_performance_mode(NativeAudio::PerformanceMode) const noexcept;
    void set_usage(NativeAudio::Usage) const noexcept;
    void set_content_type(NativeAudio::ContentType) const noexcept;
    void set_input_preset(NativeAudio::InputPreset) const noexcept;
    void set_sample_rate(std::int32_t) const noexcept;
    void set_channel_count(std::int32_t) const noexcept;
    void set_device_id(std::int32_t) const noexcept;
    void set_buffer_capacity_frames(std::int32_t) const noexcept;
};
static_assert(types::StreamBuilder<BuilderShape, NativeAudio>);
struct WrongErrorBuilder : BuilderShape {
    static std::expected<core::owned<WrongErrorBuilder>, float> create() noexcept;
};
template<class Builder> struct ModuleShape : NativeAudio { using StreamBuilder = Builder; };
struct WrongErrorProvider { using Audio = ModuleShape<WrongErrorBuilder>; };
struct ThrowingBuilder : BuilderShape {
    static std::expected<core::owned<ThrowingBuilder>, NativeAudio::Status> create() noexcept;
    // Deliberate negative contract fixture.
    void set_format(NativeAudio::Format) const noexcept(false);
};
struct ThrowingProvider { using Audio = ModuleShape<ThrowingBuilder>; };
struct MissingOpenBuilder : BuilderShape {
    static std::expected<core::owned<MissingOpenBuilder>, NativeAudio::Status> create() noexcept;
    std::expected<core::owned<NativeStream>, NativeAudio::Status> open() const noexcept = delete;
};
struct RawFormatBuilder : BuilderShape {
    static std::expected<core::owned<RawFormatBuilder>, NativeAudio::Status> create() noexcept;
    void set_format(std::int32_t) const noexcept;
};
struct WrongNativeCode : NativeAudio { using Format = std::int32_t; };

// A complete alternate provider uses different closed types and non-constexpr
// factories. Calls are observed at runtime; native handles remain real wrappers.
int runtime_factory_calls = 0;
struct RuntimeNativeValues {
    class Stream;
    class StreamBuilder;
    static constexpr std::int32_t unspecified = NativeAudio::unspecified;
    class [[clang::trivial_abi]] Direction final {
    public:
        static Direction playback() noexcept { ++runtime_factory_calls; return Direction{NativeAudio::Direction::playback()}; }
        static Direction capture() noexcept { ++runtime_factory_calls; return Direction{NativeAudio::Direction::capture()}; }
        friend bool operator==(Direction, Direction) noexcept = default;
    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit Direction(NativeAudio::Direction value) noexcept : value_(value) {}
        NativeAudio::Direction value_;
    };
    class [[clang::trivial_abi]] Format final {
    public:
        static Format unspecified() noexcept { ++runtime_factory_calls; return Format{NativeAudio::Format::unspecified()}; }
        static Format invalid() noexcept { ++runtime_factory_calls; return Format{NativeAudio::Format::invalid()}; }
        static Format signed_i16() noexcept { ++runtime_factory_calls; return Format{NativeAudio::Format::signed_i16()}; }
        static Format float32() noexcept { ++runtime_factory_calls; return Format{NativeAudio::Format::float32()}; }
        static Format packed_i24() noexcept { ++runtime_factory_calls; return Format{NativeAudio::Format::packed_i24()}; }
        static Format signed_i32() noexcept { ++runtime_factory_calls; return Format{NativeAudio::Format::signed_i32()}; }
        friend bool operator==(Format, Format) noexcept = default;
    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit Format(NativeAudio::Format value) noexcept : value_(value) {}
        NativeAudio::Format value_;
    };
    class [[clang::trivial_abi]] SharingMode final {
    public:
        static SharingMode shared() noexcept { ++runtime_factory_calls; return SharingMode{NativeAudio::SharingMode::shared()}; }
        static SharingMode exclusive() noexcept { ++runtime_factory_calls; return SharingMode{NativeAudio::SharingMode::exclusive()}; }
        friend bool operator==(SharingMode, SharingMode) noexcept = default;
    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit SharingMode(NativeAudio::SharingMode value) noexcept : value_(value) {}
        NativeAudio::SharingMode value_;
    };
    class [[clang::trivial_abi]] PerformanceMode final {
    public:
        static PerformanceMode none() noexcept { ++runtime_factory_calls; return PerformanceMode{NativeAudio::PerformanceMode::none()}; }
        static PerformanceMode power_saving() noexcept { ++runtime_factory_calls; return PerformanceMode{NativeAudio::PerformanceMode::power_saving()}; }
        static PerformanceMode low_latency() noexcept { ++runtime_factory_calls; return PerformanceMode{NativeAudio::PerformanceMode::low_latency()}; }
        friend bool operator==(PerformanceMode, PerformanceMode) noexcept = default;
    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit PerformanceMode(NativeAudio::PerformanceMode value) noexcept : value_(value) {}
        NativeAudio::PerformanceMode value_;
    };
    class [[clang::trivial_abi]] Usage final {
    public:
        static Usage media() noexcept { ++runtime_factory_calls; return Usage{NativeAudio::Usage::media()}; }
        static Usage game() noexcept { ++runtime_factory_calls; return Usage{NativeAudio::Usage::game()}; }
        static Usage voice_communication() noexcept { ++runtime_factory_calls; return Usage{NativeAudio::Usage::voice_communication()}; }
        friend bool operator==(Usage, Usage) noexcept = default;
    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit Usage(NativeAudio::Usage value) noexcept : value_(value) {}
        NativeAudio::Usage value_;
    };
    class [[clang::trivial_abi]] ContentType final {
    public:
        static ContentType speech() noexcept { ++runtime_factory_calls; return ContentType{NativeAudio::ContentType::speech()}; }
        static ContentType music() noexcept { ++runtime_factory_calls; return ContentType{NativeAudio::ContentType::music()}; }
        static ContentType movie() noexcept { ++runtime_factory_calls; return ContentType{NativeAudio::ContentType::movie()}; }
        static ContentType sonification() noexcept { ++runtime_factory_calls; return ContentType{NativeAudio::ContentType::sonification()}; }
        friend bool operator==(ContentType, ContentType) noexcept = default;
    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit ContentType(NativeAudio::ContentType value) noexcept : value_(value) {}
        NativeAudio::ContentType value_;
    };
    class [[clang::trivial_abi]] InputPreset final {
    public:
        static InputPreset generic() noexcept { ++runtime_factory_calls; return InputPreset{NativeAudio::InputPreset::generic()}; }
        static InputPreset camcorder() noexcept { ++runtime_factory_calls; return InputPreset{NativeAudio::InputPreset::camcorder()}; }
        static InputPreset voice_recognition() noexcept { ++runtime_factory_calls; return InputPreset{NativeAudio::InputPreset::voice_recognition()}; }
        static InputPreset voice_communication() noexcept { ++runtime_factory_calls; return InputPreset{NativeAudio::InputPreset::voice_communication()}; }
        static InputPreset unprocessed() noexcept { ++runtime_factory_calls; return InputPreset{NativeAudio::InputPreset::unprocessed()}; }
        static InputPreset voice_performance() noexcept { ++runtime_factory_calls; return InputPreset{NativeAudio::InputPreset::voice_performance()}; }
        friend bool operator==(InputPreset, InputPreset) noexcept = default;
    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit InputPreset(NativeAudio::InputPreset value) noexcept : value_(value) {}
        NativeAudio::InputPreset value_;
    };
    class [[clang::trivial_abi]] State final {
    public:
        static State uninitialized() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::uninitialized()}; }
        static State unknown() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::unknown()}; }
        static State open() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::open()}; }
        static State starting() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::starting()}; }
        static State started() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::started()}; }
        static State pausing() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::pausing()}; }
        static State paused() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::paused()}; }
        static State flushing() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::flushing()}; }
        static State flushed() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::flushed()}; }
        static State stopping() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::stopping()}; }
        static State stopped() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::stopped()}; }
        static State closing() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::closing()}; }
        static State closed() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::closed()}; }
        static State disconnected() noexcept { ++runtime_factory_calls; return State{NativeAudio::State::disconnected()}; }
        friend bool operator==(State, State) noexcept = default;
    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit State(NativeAudio::State value) noexcept : value_(value) {}
        NativeAudio::State value_;
    };
    class [[clang::trivial_abi]] Clock final {
    public:
        static Clock monotonic() noexcept { ++runtime_factory_calls; return Clock{NativeAudio::Clock::monotonic()}; }
        static Clock boottime() noexcept { ++runtime_factory_calls; return Clock{NativeAudio::Clock::boottime()}; }
        friend bool operator==(Clock, Clock) noexcept = default;
    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit Clock(NativeAudio::Clock value) noexcept : value_(value) {}
        NativeAudio::Clock value_;
    };
    class [[clang::trivial_abi]] Status final {
    public:
        static Status ok() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::ok()}; }
        static Status disconnected() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::disconnected()}; }
        static Status illegal_argument() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::illegal_argument()}; }
        static Status internal() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::internal()}; }
        static Status invalid_state() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::invalid_state()}; }
        static Status invalid_handle() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::invalid_handle()}; }
        static Status unimplemented() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::unimplemented()}; }
        static Status unavailable() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::unavailable()}; }
        static Status no_free_handles() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::no_free_handles()}; }
        static Status no_memory() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::no_memory()}; }
        static Status null_value() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::null_value()}; }
        static Status timeout() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::timeout()}; }
        static Status would_block() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::would_block()}; }
        static Status invalid_format() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::invalid_format()}; }
        static Status out_of_range() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::out_of_range()}; }
        static Status no_service() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::no_service()}; }
        static Status invalid_rate() noexcept { ++runtime_factory_calls; return Status{NativeAudio::Status::invalid_rate()}; }
        std::int32_t native_code() const noexcept { return value_.native_code(); }
        friend bool operator==(Status, Status) noexcept = default;
    private:
        friend class Stream;
        friend class StreamBuilder;
        explicit Status(NativeAudio::Status value) noexcept : value_(value) {}
        NativeAudio::Status value_;
    };
};
class [[clang::trivial_abi]] RuntimeNativeValues::Stream final {
public:
    Stream() noexcept = default;
    bool valid() const noexcept { return view_.valid(); }
    void release() noexcept { view_.release(); }
    Status close() noexcept { return Status{view_.close()}; }
    Status request_start() const noexcept { return Status{view_.request_start()}; }
    Status request_pause() const noexcept { return Status{view_.request_pause()}; }
    Status request_flush() const noexcept { return Status{view_.request_flush()}; }
    Status request_stop() const noexcept { return Status{view_.request_stop()}; }
    std::expected<std::int32_t, Status> read(void* buffer, std::int32_t frames, std::int64_t timeout) const noexcept {
        auto result = view_.read(buffer, frames, timeout);
        if (!result) return std::unexpected(Status{result.error()});
        return *result;
    }
    std::expected<std::int32_t, Status> write(const void* buffer, std::int32_t frames, std::int64_t timeout) const noexcept {
        auto result = view_.write(buffer, frames, timeout);
        if (!result) return std::unexpected(Status{result.error()});
        return *result;
    }
    Status wait_for_state_change(State input, State& next, std::int64_t timeout) const noexcept {
        auto native_next = next.value_;
        const auto status = view_.wait_for_state_change(input.value_, native_next, timeout);
        next = State{native_next};
        return Status{status};
    }
    Status get_timestamp(Clock clock, std::int64_t& position, std::int64_t& time) const noexcept {
        return Status{view_.get_timestamp(clock.value_, position, time)};
    }
    std::expected<std::int32_t, Status> set_buffer_size_frames(std::int32_t frames) const noexcept {
        auto result = view_.set_buffer_size_frames(frames);
        if (!result) return std::unexpected(Status{result.error()});
        return *result;
    }
    State state() const noexcept { return State{view_.state()}; }
    Direction direction() const noexcept { return Direction{view_.direction()}; }
    Format format() const noexcept { return Format{view_.format()}; }
    SharingMode sharing_mode() const noexcept { return SharingMode{view_.sharing_mode()}; }
    PerformanceMode performance_mode() const noexcept { return PerformanceMode{view_.performance_mode()}; }
    std::int32_t sample_rate() const noexcept { return view_.sample_rate(); }
    std::int32_t channel_count() const noexcept { return view_.channel_count(); }
    std::int32_t device_id() const noexcept { return view_.device_id(); }
    std::int32_t frames_per_burst() const noexcept { return view_.frames_per_burst(); }
    std::int32_t buffer_capacity_frames() const noexcept { return view_.buffer_capacity_frames(); }
    std::int32_t buffer_size_frames() const noexcept { return view_.buffer_size_frames(); }
    std::int32_t xrun_count() const noexcept { return view_.xrun_count(); }
    std::int64_t frames_read() const noexcept { return view_.frames_read(); }
    std::int64_t frames_written() const noexcept { return view_.frames_written(); }
private:
    friend class StreamBuilder;
    explicit Stream(NativeStream view) noexcept : view_(view) {}
    NativeStream view_;
};
class [[clang::trivial_abi]] RuntimeNativeValues::StreamBuilder final {
public:
    StreamBuilder() noexcept = default;
    static std::expected<core::owned<StreamBuilder>, Status> create() noexcept {
        auto result = NativeBuilder::create();
        if (!result) return std::unexpected(Status{result.error()});
        return core::owned<StreamBuilder>::adopt(StreamBuilder{result->detach()});
    }
    bool valid() const noexcept { return view_.valid(); }
    void release() noexcept { view_.release(); }
    std::expected<core::owned<Stream>, Status> open() const noexcept {
        auto result = view_.open();
        if (!result) return std::unexpected(Status{result.error()});
        return core::owned<Stream>::adopt(Stream{result->detach()});
    }
    void set_direction(Direction value) const noexcept { view_.set_direction(value.value_); }
    void set_format(Format value) const noexcept { view_.set_format(value.value_); }
    void set_sharing_mode(SharingMode value) const noexcept { view_.set_sharing_mode(value.value_); }
    void set_performance_mode(PerformanceMode value) const noexcept { view_.set_performance_mode(value.value_); }
    void set_usage(Usage value) const noexcept { view_.set_usage(value.value_); }
    void set_content_type(ContentType value) const noexcept { view_.set_content_type(value.value_); }
    void set_input_preset(InputPreset value) const noexcept { view_.set_input_preset(value.value_); }
    void set_sample_rate(std::int32_t value) const noexcept { view_.set_sample_rate(value); }
    void set_channel_count(std::int32_t value) const noexcept { view_.set_channel_count(value); }
    void set_device_id(std::int32_t value) const noexcept { view_.set_device_id(value); }
    void set_buffer_capacity_frames(std::int32_t value) const noexcept { view_.set_buffer_capacity_frames(value); }
private:
    explicit StreamBuilder(NativeBuilder view) noexcept : view_(view) {}
    NativeBuilder view_;
};
struct RuntimeValueProvider { using Audio = RuntimeNativeValues; };
template<class T> concept CompileTimeFormat = requires {
    typename std::bool_constant<(T::Format::signed_i16() == T::Format::signed_i16())>;
};
static_assert(!CompileTimeFormat<RuntimeNativeValues>);
static_assert(CompileTimeFormat<NativeAudio>);
struct WrongModuleStream : NativeAudio { using Stream = NativeBuilder; };
struct BuilderOnlyProvider { using Audio = NativeBuilder; };
static_assert(types::Component<ModuleShape<BuilderShape>>);
static_assert(!types::Provider<MissingProvider>);
static_assert(!types::Provider<WrongErrorProvider>);
static_assert(!types::Provider<ThrowingProvider>);
static_assert(!types::StreamBuilder<MissingOpenBuilder, NativeAudio>);
static_assert(!types::StreamBuilder<RawFormatBuilder, NativeAudio>);
static_assert(!types::Component<WrongNativeCode> && !types::Component<WrongModuleStream>);
static_assert(types::Component<RuntimeNativeValues> && types::Provider<RuntimeValueProvider>);
static_assert(!types::Provider<BuilderOnlyProvider>);
static_assert(core::Reference<NativeBuilder> && core::Reference<NativeStream>);
static_assert(core::Reference<FrontBuilder> && core::Reference<FrontStream>);
static_assert(!std::same_as<FrontBuilder, NativeBuilder> && !std::same_as<FrontStream, NativeStream>);
static_assert(!std::is_copy_constructible_v<core::owned<NativeBuilder>>);
static_assert(!std::is_copy_constructible_v<core::owned<NativeStream>>);
static_assert(!std::is_copy_constructible_v<core::owned<FrontStream>>);
static_assert(sizeof(FrontBuilder) == sizeof(AAudioStreamBuilder*));
static_assert(sizeof(FrontStream) == sizeof(AAudioStream*));
static_assert(sizeof(core::owned<FrontStream>) == sizeof(AAudioStream*));
static_assert(std::same_as<decltype(Config{}.direction), NativeAudio::Direction>);
static_assert(std::same_as<decltype(Config{}.format), std::optional<NativeAudio::Format>>);
static_assert(std::same_as<decltype(Config{}.sharing_mode), NativeAudio::SharingMode>);
static_assert(std::same_as<decltype(Config{}.performance_mode), NativeAudio::PerformanceMode>);
static_assert(std::same_as<decltype(Config{}.usage), NativeAudio::Usage>);
static_assert(std::same_as<decltype(Config{}.content_type), NativeAudio::ContentType>);
static_assert(std::same_as<decltype(Config{}.input_preset), NativeAudio::InputPreset>);
static_assert(std::same_as<decltype(std::declval<const FrontStream&>().state()),
                           std::expected<NativeAudio::State, Audio::Error>>);
using RuntimeAudio = sdk::media::Audio<RuntimeValueProvider>;
static_assert(std::same_as<decltype(RuntimeAudio::Configuration{}.direction), RuntimeNativeValues::Direction>);
static_assert(std::same_as<decltype(RuntimeAudio::Configuration{}.format), std::optional<RuntimeNativeValues::Format>>);
static_assert(std::same_as<decltype(std::declval<RuntimeAudio::Properties>().format), RuntimeNativeValues::Format>);
static_assert(std::same_as<decltype(std::declval<RuntimeAudio::Error>().code), RuntimeNativeValues::Status>);
static_assert(std::same_as<decltype(std::declval<const RuntimeAudio::Stream&>().state()),
                           std::expected<RuntimeNativeValues::State, RuntimeAudio::Error>>);
static_assert(std::same_as<decltype(std::declval<Audio::Properties>().format), NativeAudio::Format>);
static_assert(std::same_as<decltype(std::declval<Audio::Error>().code), NativeAudio::Status>);
static_assert(backend::contracts::ClosedCode<Code>);
static_assert(backend::contracts::ClosedCode<NativeAudio::State> && backend::contracts::ClosedCode<NativeAudio::Format>);
static_assert(!std::is_default_constructible_v<Code> && !std::is_constructible_v<Code, int>);

static_assert(types::Direction<NativeAudio::Direction>);
static_assert(types::Format<NativeAudio::Format>);
static_assert(types::SharingMode<NativeAudio::SharingMode>);
static_assert(types::PerformanceMode<NativeAudio::PerformanceMode>);
static_assert(types::Usage<NativeAudio::Usage>);
static_assert(types::ContentType<NativeAudio::ContentType>);
static_assert(types::InputPreset<NativeAudio::InputPreset>);
static_assert(types::State<NativeAudio::State>);
static_assert(types::Clock<NativeAudio::Clock>);
static_assert(types::Status<NativeAudio::Status>);
template<class B, class Value> concept AcceptsDirection = requires(const B& builder, Value value) {
    builder.set_direction(value);
};
template<class B, class Value> concept AcceptsFormat = requires(const B& builder, Value value) {
    builder.set_format(value);
};
static_assert(!AcceptsDirection<NativeBuilder, std::int32_t>);
static_assert(!AcceptsDirection<NativeBuilder, NativeAudio::Format>);
static_assert(!AcceptsFormat<NativeBuilder, std::int32_t>);
static_assert(!AcceptsFormat<NativeBuilder, NativeAudio::Direction>);
template<class S, class Value> concept AcceptsState = requires(const S& stream, Value value) {
    stream.wait_for_state_change(value, 0ns);
};
template<class S, class Value> concept AcceptsClock = requires(const S& stream, Value value) {
    stream.timestamp(value);
};
static_assert(AcceptsState<FrontStream, NativeAudio::State> && !AcceptsState<FrontStream, std::int32_t>);
static_assert(!AcceptsState<FrontStream, NativeAudio::Clock> && !AcceptsState<FrontStream, RuntimeNativeValues::State>);
static_assert(AcceptsClock<FrontStream, NativeAudio::Clock> && !AcceptsClock<FrontStream, std::int32_t>);
static_assert(!AcceptsClock<FrontStream, NativeAudio::State> && !AcceptsClock<FrontStream, RuntimeNativeValues::Clock>);
static_assert(!std::is_assignable_v<decltype(Config{}.direction)&, std::int32_t>);
static_assert(!std::is_assignable_v<decltype(Config{}.format)&, NativeAudio::Direction>);

template<class T> concept ReexportsCodes = requires { typename T::Format; } ||
    requires { typename T::Direction; } || requires { typename T::SharingMode; } ||
    requires { typename T::PerformanceMode; } || requires { typename T::Usage; } ||
    requires { typename T::ContentType; } || requires { typename T::InputPreset; } ||
    requires { typename T::State; } || requires { typename T::Clock; } ||
    requires { typename T::Status; } || requires { typename T::ErrorCode; } || requires { typename T::Code; };
template<class T> concept ReexportsRecords = requires { typename T::Configuration; } ||
    requires { typename T::Properties; } || requires { typename T::Error; };
static_assert(!ReexportsCodes<Audio> && !ReexportsCodes<RuntimeAudio>);
static_assert(!ReexportsCodes<Config> && !ReexportsCodes<Audio::Properties>);
static_assert(!ReexportsCodes<Audio::Error> && !ReexportsCodes<FrontStream> && !ReexportsCodes<FrontBuilder>);
static_assert(!ReexportsRecords<FrontStream> && !ReexportsRecords<FrontBuilder>);
static_assert(!ReexportsCodes<NativeStream> && !ReexportsCodes<NativeBuilder>);
static_assert(!ReexportsRecords<NativeAudio> && !ReexportsRecords<NativeStream> && !ReexportsRecords<NativeBuilder>);

template<class T>
bool error_is(const std::expected<T, Audio::Error>& result, Code code,
              const char* label, std::optional<std::int32_t> native = std::nullopt) noexcept {
    if (!check(!result, label)) return false;
    check(result.error().code == code, label);
    check(!result.error().operation.empty() && !result.error().message().empty(), "error diagnostics retained");
    if (native) check(result.error().code.native_code() == *native, "exact native status retained");
    return true;
}

core::owned<FrontBuilder> builder() noexcept {
    auto result = FrontBuilder::create();
    if (!check(result.has_value(), "create test builder")) std::abort();
    return std::move(*result);
}

core::owned<FrontStream> stream(const Config& config = {}) noexcept {
    auto owner = builder();
    if (!check(owner->configure(config).has_value(), "configure test builder")) std::abort();
    auto result = owner->open();
    if (!check(result.has_value(), "open test stream")) std::abort();
    return std::move(*result);
}

void runtime_native_values() noexcept {
    fixture::reset();
    runtime_factory_calls = 0;
    {
        auto result = RuntimeAudio::StreamBuilder::create();
        if (!check(result.has_value(), "runtime-value provider creates a frontend builder")) return;
        auto builder = std::move(*result);
        RuntimeAudio::Configuration config;
        config.format = RuntimeNativeValues::Format::signed_i16();
        config.usage = RuntimeNativeValues::Usage::game();
        config.channel_count = 1;
        check(builder->configure(config).has_value(), "runtime backend values configure the frontend directly");
        check(fixture::live_builder()->format == AAUDIO_FORMAT_PCM_I16 &&
              fixture::live_builder()->usage == AAUDIO_USAGE_GAME,
              "runtime backend format and usage retain their exact values");
        auto opened = builder->open();
        if (!check(opened.has_value(), "runtime-value provider opens and validates actual properties")) return;
        auto stream = std::move(*opened);
        const auto factory_calls = runtime_factory_calls;
        auto properties = stream->properties();
        const auto direct_state = stream->state();
        check(runtime_factory_calls == factory_calls, "frontend queries require no runtime category mapping factories");
        check(direct_state == RuntimeNativeValues::State::open(), "runtime state result uses the exact backend value type");
        check(properties && properties->format == RuntimeNativeValues::Format::signed_i16() &&
              properties->direction == RuntimeNativeValues::Direction::playback(),
              "frontend properties retain exact runtime backend types");
        check(stream->state() == RuntimeNativeValues::State::open(), "runtime backend state passes through directly");
        check(stream->request_start().has_value(), "runtime success status is accepted");
        check(stream->wait_for_state_change(RuntimeNativeValues::State::open(), 0ns) == RuntimeNativeValues::State::started(),
              "runtime backend states pass through a wait unchanged");
        check(stream->timestamp(RuntimeNativeValues::Clock::monotonic()).has_value() && control.last_clock == CLOCK_MONOTONIC,
              "runtime backend clock passes directly to timestamp query");
        alignas(std::int16_t) std::array<std::byte, 4> samples{};
        check(stream->write(samples, 2, 0ns) == 2, "runtime sample format participates in transfer validation");
        control.request_result = AAUDIO_ERROR_DISCONNECTED;
        auto failed = stream->request_start();
        check(!failed && failed.error().code == RuntimeNativeValues::Status::disconnected() &&
              failed.error().code.native_code() == AAUDIO_ERROR_DISCONNECTED,
              "runtime backend status passes through without constant evaluation");
        control.request_result = -123456;
        auto unknown = stream->request_start();
        check(!unknown && unknown.error().code.native_code() == -123456,
              "runtime backend unknown status survives the frontend unchanged");
        control.request_result = AAUDIO_OK;
        fixture::live_stream()->state = 999;
        const auto future = stream->state();
        check(future && *future != RuntimeNativeValues::State::unknown(), "runtime unknown state remains an opaque backend value");
        if (future) {
            check(stream->wait_for_state_change(*future, 0ns).has_value() && control.last_wait_input == 999,
                  "runtime unknown state can be supplied directly to the backend wait");
        }
    }
    check(control.deletes == 1 && control.closes == 1, "runtime-value provider retains exact ownership cleanup");
    check(runtime_factory_calls > 0, "non-constexpr code factories actually ran");
    fixture::reset();
}

void thin_native_calls() noexcept {
    fixture::reset();
    {
        auto result = NativeBuilder::create();
        if (!check(result.has_value(), "thin builder acquires a native owner")) return;
        auto owner = std::move(*result);
        const auto view = owner.get();
        const auto copied = view;
        check(copied.native_handle() == view.native_handle(), "native view copy preserves pointer identity");
        const auto typed_setter = [&]<backend::contracts::ClosedCode Value>(
                void (NativeBuilder::*call)(Value) const noexcept, Value value,
                std::int32_t expected, std::int32_t AAudioStreamBuilder::*field) noexcept {
            const auto calls = control.setters;
            (view.*call)(value);
            check(control.setters == calls + 1, "typed native setter makes exactly one C API call");
            check(view.native_handle()->*field == expected, "typed native setter forwards its named native value");
        };
        typed_setter(&NativeBuilder::set_direction, NativeAudio::Direction::playback(),
                     AAUDIO_DIRECTION_OUTPUT, &AAudioStreamBuilder::direction);
        typed_setter(&NativeBuilder::set_direction, NativeAudio::Direction::capture(),
                     AAUDIO_DIRECTION_INPUT, &AAudioStreamBuilder::direction);
        typed_setter(&NativeBuilder::set_format, NativeAudio::Format::unspecified(),
                     AAUDIO_FORMAT_UNSPECIFIED, &AAudioStreamBuilder::format);
        typed_setter(&NativeBuilder::set_format, NativeAudio::Format::invalid(),
                     AAUDIO_FORMAT_INVALID, &AAudioStreamBuilder::format);
        typed_setter(&NativeBuilder::set_format, NativeAudio::Format::signed_i16(),
                     AAUDIO_FORMAT_PCM_I16, &AAudioStreamBuilder::format);
        typed_setter(&NativeBuilder::set_format, NativeAudio::Format::float32(),
                     AAUDIO_FORMAT_PCM_FLOAT, &AAudioStreamBuilder::format);
        typed_setter(&NativeBuilder::set_format, NativeAudio::Format::packed_i24(),
                     AAUDIO_FORMAT_PCM_I24_PACKED, &AAudioStreamBuilder::format);
        typed_setter(&NativeBuilder::set_format, NativeAudio::Format::signed_i32(),
                     AAUDIO_FORMAT_PCM_I32, &AAudioStreamBuilder::format);
        typed_setter(&NativeBuilder::set_sharing_mode, NativeAudio::SharingMode::shared(),
                     AAUDIO_SHARING_MODE_SHARED, &AAudioStreamBuilder::sharing);
        typed_setter(&NativeBuilder::set_sharing_mode, NativeAudio::SharingMode::exclusive(),
                     AAUDIO_SHARING_MODE_EXCLUSIVE, &AAudioStreamBuilder::sharing);
        typed_setter(&NativeBuilder::set_performance_mode, NativeAudio::PerformanceMode::none(),
                     AAUDIO_PERFORMANCE_MODE_NONE, &AAudioStreamBuilder::performance);
        typed_setter(&NativeBuilder::set_performance_mode, NativeAudio::PerformanceMode::power_saving(),
                     AAUDIO_PERFORMANCE_MODE_POWER_SAVING, &AAudioStreamBuilder::performance);
        typed_setter(&NativeBuilder::set_performance_mode, NativeAudio::PerformanceMode::low_latency(),
                     AAUDIO_PERFORMANCE_MODE_LOW_LATENCY, &AAudioStreamBuilder::performance);
        typed_setter(&NativeBuilder::set_usage, NativeAudio::Usage::media(),
                     AAUDIO_USAGE_MEDIA, &AAudioStreamBuilder::usage);
        typed_setter(&NativeBuilder::set_usage, NativeAudio::Usage::game(),
                     AAUDIO_USAGE_GAME, &AAudioStreamBuilder::usage);
        typed_setter(&NativeBuilder::set_usage, NativeAudio::Usage::voice_communication(),
                     AAUDIO_USAGE_VOICE_COMMUNICATION, &AAudioStreamBuilder::usage);
        typed_setter(&NativeBuilder::set_content_type, NativeAudio::ContentType::speech(),
                     AAUDIO_CONTENT_TYPE_SPEECH, &AAudioStreamBuilder::content);
        typed_setter(&NativeBuilder::set_content_type, NativeAudio::ContentType::music(),
                     AAUDIO_CONTENT_TYPE_MUSIC, &AAudioStreamBuilder::content);
        typed_setter(&NativeBuilder::set_content_type, NativeAudio::ContentType::movie(),
                     AAUDIO_CONTENT_TYPE_MOVIE, &AAudioStreamBuilder::content);
        typed_setter(&NativeBuilder::set_content_type, NativeAudio::ContentType::sonification(),
                     AAUDIO_CONTENT_TYPE_SONIFICATION, &AAudioStreamBuilder::content);
        typed_setter(&NativeBuilder::set_input_preset, NativeAudio::InputPreset::generic(),
                     AAUDIO_INPUT_PRESET_GENERIC, &AAudioStreamBuilder::preset);
        typed_setter(&NativeBuilder::set_input_preset, NativeAudio::InputPreset::camcorder(),
                     AAUDIO_INPUT_PRESET_CAMCORDER, &AAudioStreamBuilder::preset);
        typed_setter(&NativeBuilder::set_input_preset, NativeAudio::InputPreset::voice_recognition(),
                     AAUDIO_INPUT_PRESET_VOICE_RECOGNITION, &AAudioStreamBuilder::preset);
        typed_setter(&NativeBuilder::set_input_preset, NativeAudio::InputPreset::voice_communication(),
                     AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION, &AAudioStreamBuilder::preset);
        typed_setter(&NativeBuilder::set_input_preset, NativeAudio::InputPreset::unprocessed(),
                     AAUDIO_INPUT_PRESET_UNPROCESSED, &AAudioStreamBuilder::preset);
        typed_setter(&NativeBuilder::set_input_preset, NativeAudio::InputPreset::voice_performance(),
                     AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE, &AAudioStreamBuilder::preset);
        struct Setter {
            void (NativeBuilder::*call)(std::int32_t) const noexcept;
            std::int32_t value;
            std::int32_t AAudioStreamBuilder::*field;
        };
        const std::array setters{
            // The backend forwards; only the frontend rejects this request.
            Setter{&NativeBuilder::set_sample_rate, -7, &AAudioStreamBuilder::rate},
            Setter{&NativeBuilder::set_channel_count, 1, &AAudioStreamBuilder::channels},
            Setter{&NativeBuilder::set_device_id, 3, &AAudioStreamBuilder::device},
            Setter{&NativeBuilder::set_buffer_capacity_frames, 256, &AAudioStreamBuilder::capacity}};
        for (const auto& setter : setters) {
            const auto calls = control.setters;
            (view.*setter.call)(setter.value);
            check(control.setters == calls + 1, "numeric native setter makes exactly one C API call");
            check(view.native_handle()->*setter.field == setter.value, "numeric native setter forwards its exact argument");
        }
        view.set_direction(NativeAudio::Direction::playback());
        control.forced_format = 99;
        auto opened = owner->open();
        if (!check(opened.has_value(), "native open does not apply frontend PCM policy")) return;
        auto stream = std::move(*opened);
        check(stream->format() != NativeAudio::Format::signed_i16() &&
              stream->format() != NativeAudio::Format::float32() && stream->sample_rate() == -7,
              "unknown native categorical properties remain typed without frontend policy");
        control.request_result = AAUDIO_ERROR_DISCONNECTED;
        const auto calls = control.controls;
        check(stream->request_start() == NativeAudio::Status::disconnected() && control.controls == calls + 1,
              "native control forwards one call and exact status");
        control.request_result = AAUDIO_OK;
        control.wait_result = AAUDIO_ERROR_TIMEOUT;
        auto next = NativeAudio::State::unknown();
        check(stream->wait_for_state_change(NativeAudio::State::open(), next, 41) == NativeAudio::Status::timeout(),
              "native state wait preserves native timeout status");
        check(control.last_wait_input == AAUDIO_STREAM_STATE_OPEN && control.last_timeout == 41,
              "native state wait forwards input state and nanoseconds");
    }
    check(control.deletes == 1 && control.closes == 1, "native owner cleanup remains exact");
    fixture::reset();
}

void typed_native_statuses() noexcept {
    const std::array statuses{
        std::pair{NativeAudio::Status::ok(), AAUDIO_OK},
        std::pair{NativeAudio::Status::disconnected(), AAUDIO_ERROR_DISCONNECTED},
        std::pair{NativeAudio::Status::illegal_argument(), AAUDIO_ERROR_ILLEGAL_ARGUMENT},
        std::pair{NativeAudio::Status::internal(), AAUDIO_ERROR_INTERNAL},
        std::pair{NativeAudio::Status::invalid_state(), AAUDIO_ERROR_INVALID_STATE},
        std::pair{NativeAudio::Status::invalid_handle(), AAUDIO_ERROR_INVALID_HANDLE},
        std::pair{NativeAudio::Status::unimplemented(), AAUDIO_ERROR_UNIMPLEMENTED},
        std::pair{NativeAudio::Status::unavailable(), AAUDIO_ERROR_UNAVAILABLE},
        std::pair{NativeAudio::Status::no_free_handles(), AAUDIO_ERROR_NO_FREE_HANDLES},
        std::pair{NativeAudio::Status::no_memory(), AAUDIO_ERROR_NO_MEMORY},
        std::pair{NativeAudio::Status::null_value(), AAUDIO_ERROR_NULL},
        std::pair{NativeAudio::Status::timeout(), AAUDIO_ERROR_TIMEOUT},
        std::pair{NativeAudio::Status::would_block(), AAUDIO_ERROR_WOULD_BLOCK},
        std::pair{NativeAudio::Status::invalid_format(), AAUDIO_ERROR_INVALID_FORMAT},
        std::pair{NativeAudio::Status::out_of_range(), AAUDIO_ERROR_OUT_OF_RANGE},
        std::pair{NativeAudio::Status::no_service(), AAUDIO_ERROR_NO_SERVICE},
        std::pair{NativeAudio::Status::invalid_rate(), AAUDIO_ERROR_INVALID_RATE}
    };
    for (const auto& [status, number] : statuses)
        check(status.native_code() == number, "named native status preserves the exact diagnostic code");
    fixture::reset();
    {
        auto owner = stream();
        for (const auto& [status, number] : statuses) {
            if (status == NativeAudio::Status::ok()) continue;
            control.request_result = number;
            error_is(owner->request_start(), status, "frontend preserves each exact backend status", number);
        }
        control.request_result = -123456;
        const auto unknown = owner->request_start();
        check(!unknown && unknown.error().code.native_code() == -123456,
              "frontend control retains unknown native status without classifying it");
        control.request_result = AAUDIO_OK;
        control.size_result = -123457;
        const auto resized = owner->set_buffer_size_frames(64);
        check(!resized && resized.error().code.native_code() == -123457,
              "frontend count-or-error result retains an unknown native status");
        control.close_result = -123458;
        auto detached = owner.detach();
        const auto closed = detached.close();
        check(!closed && closed.error().code.native_code() == -123458 && detached.valid(),
              "frontend unknown close status preserves ownership for retry");
        control.close_result = AAUDIO_OK;
        check(detached.close().has_value() && !detached.valid(), "frontend close retry releases the retained view");
    }
    fixture::reset();
    {
        auto result = NativeBuilder::create();
        if (!check(result.has_value(), "create typed status fixture")) return;
        auto opened = (*result)->open();
        if (!check(opened.has_value(), "open typed status fixture")) return;
        auto owner = std::move(*opened);
        constexpr std::int32_t unknown = -123456;
        control.request_result = unknown;
        auto status = owner->request_start();
        check(status != NativeAudio::Status::ok() && status.native_code() == unknown,
              "unknown native control result stays typed and exact");
        control.request_result = AAUDIO_OK;
        control.size_result = unknown;
        const auto resized = owner->set_buffer_size_frames(64);
        check(!resized && resized.error().native_code() == unknown,
              "count-or-error API separates an unknown native failure from a frame count");
        control.close_result = unknown;
        auto detached = owner.detach();
        const auto rejected = detached.close();
        check(rejected.native_code() == unknown && detached.valid(),
              "unknown close failure retains typed status and ownership for retry");
        control.close_result = AAUDIO_OK;
        check(detached.close() == NativeAudio::Status::ok() && !detached.valid(),
              "typed close retry releases the retained stream");
    }
    fixture::reset();
}

void ownership() noexcept {
    fixture::reset();
    {
        FrontBuilder empty_builder;
        FrontStream empty_stream;
        empty_builder.release();
        empty_stream.release();
        check(empty_stream.close().has_value(), "empty close is safe");
        check(!empty_builder.valid() && !empty_stream.valid(), "default views are empty");
        error_is(empty_builder.configure({}), Code::invalid_state(), "empty configure");
        error_is(empty_builder.open(), Code::invalid_state(), "empty open");
        error_is(empty_stream.properties(), Code::invalid_state(), "empty properties");
        error_is(empty_stream.state(), Code::invalid_state(), "empty state");
        error_is(empty_stream.timestamp(NativeAudio::Clock::monotonic()), Code::invalid_state(), "empty timestamp");
        error_is(empty_stream.wait_for_state_change(NativeAudio::State::open(), 0ns), Code::invalid_state(), "empty wait");
        error_is(empty_stream.request_start(), Code::invalid_state(), "empty start");
        error_is(empty_stream.request_pause(), Code::invalid_state(), "empty pause");
        error_is(empty_stream.request_flush(), Code::invalid_state(), "empty flush");
        error_is(empty_stream.request_stop(), Code::invalid_state(), "empty stop");
        error_is(empty_stream.set_buffer_size_frames(32), Code::invalid_state(), "empty buffer size");
        error_is(empty_stream.read({}, 0, 0ns), Code::invalid_state(), "empty read");
        error_is(empty_stream.write({}, 0, 0ns), Code::invalid_state(), "empty write");
        check(control.creates == 0 && control.close_attempts == 0, "empty operations never call native acquisition/cleanup");
    }
    control.create_result = AAUDIO_ERROR_NO_MEMORY;
    error_is(FrontBuilder::create(), Code::no_memory(), "native create error", AAUDIO_ERROR_NO_MEMORY);
    control.create_result = AAUDIO_OK;
    control.create_null_success = true;
    error_is(FrontBuilder::create(), Code::ok(), "invalid native success without builder", AAUDIO_OK);
    control.create_null_success = false;
    {
        auto first = builder();
        const auto first_view = first.get();
        const auto copied_view = first_view;
        check(copied_view.valid() && first_view.valid() && control.deletes == 0, "ordinary builder view copy keeps the same live resource");
        auto moved = std::move(first);
        check(!first->valid() && moved->valid(), "builder move clears source owner");
        auto second = builder();
        const auto deletes_before = control.deletes;
        second = std::move(moved);
        check(control.deletes == deletes_before + 1, "move assignment releases prior builder exactly once");
        auto detached = second.detach();
        check(!second->valid() && detached.valid(), "builder detach transfers obligation");
        detached.release();
        detached.release();
    }
    check(control.deletes == 2, "each successful builder released once");
    {
        auto owner = stream();
        check(control.deletes == 3, "stream does not require builder lifetime");
        const auto copy = owner.get();
        check(copy.valid() && owner->valid() && control.closes == 0, "stream view copy preserves its live resource");
        auto moved = std::move(owner);
        check(!owner->valid() && moved->valid(), "stream move clears source owner");
        auto second = stream();
        second = std::move(moved);
        check(control.closes == 1, "stream move assignment closes only old destination");
        auto detached = second.detach();
        control.close_result = AAUDIO_ERROR_INVALID_STATE;
        error_is(detached.close(), Code::invalid_state(), "close error preserved", AAUDIO_ERROR_INVALID_STATE);
        check(detached.valid() && control.closes == 1, "rejected close preserves ownership for retry");
        second = core::owned<FrontStream>::adopt(detached);
        control.close_result = AAUDIO_OK;
        auto retry = second.detach();
        check(retry.close().has_value() && !retry.valid(), "successful explicit close invalidates view");
        check(retry.close().has_value(), "repeated empty close does not touch native stream");
    }
    check(control.closes == 2 && control.close_attempts == 3, "close failure does not double-delete");
    fixture::reset();
}

void configuration() noexcept {
    auto owner = builder();
    Config config;
    config.direction = NativeAudio::Direction::capture();
    config.format = NativeAudio::Format::signed_i16();
    config.sharing_mode = NativeAudio::SharingMode::exclusive();
    config.performance_mode = NativeAudio::PerformanceMode::low_latency();
    config.usage = NativeAudio::Usage::game();
    config.content_type = NativeAudio::ContentType::speech();
    config.input_preset = NativeAudio::InputPreset::unprocessed();
    config.sample_rate_hz = 44100;
    config.channel_count = 1;
    config.device_id = 7;
    config.buffer_capacity_frames = 256;
    check(owner->configure(config).has_value(), "all requested configuration fields accepted");
    const auto* native = fixture::live_builder();
    check(native->direction == AAUDIO_DIRECTION_INPUT && native->format == AAUDIO_FORMAT_PCM_I16, "backend direction and sample format pass through directly");
    check(native->sharing == AAUDIO_SHARING_MODE_EXCLUSIVE && native->performance == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY, "backend sharing/performance values pass through directly");
    check(native->usage == AAUDIO_USAGE_GAME && native->content == AAUDIO_CONTENT_TYPE_SPEECH && native->preset == AAUDIO_INPUT_PRESET_UNPROCESSED, "usage/content/preset forwarded");
    check(native->rate == 44100 && native->channels == 1 && native->device == 7 && native->capacity == 256, "numeric requests forwarded");
    const auto before = *native;
    const auto setters_before = control.setters;
    const std::array numeric_fields{&Config::sample_rate_hz, &Config::channel_count, &Config::device_id, &Config::buffer_capacity_frames};
    for (const auto field : numeric_fields) {
        for (const auto bad : {0, -1}) {
            auto invalid = config;
            invalid.*field = bad;
            invalid.direction = NativeAudio::Direction::playback();
            error_is(owner->configure(invalid), Code::illegal_argument(), "invalid numeric request rejected before mutation", AAUDIO_ERROR_ILLEGAL_ARGUMENT);
            check(control.setters == setters_before && native->direction == before.direction && native->rate == before.rate, "rejected configure is atomic");
        }
    }
    check(owner->configure({}).has_value(), "configuration can be reset for builder reuse");
    check(native->rate == 0 && native->channels == 0 && native->device == 0 && native->capacity == 0 && native->format == 0, "nullopt clears all prior optional requests");
    control.open_result = AAUDIO_ERROR_UNAVAILABLE;
    error_is(owner->open(), Code::unavailable(), "open failure preserved", AAUDIO_ERROR_UNAVAILABLE);
    control.open_result = AAUDIO_OK;
    control.open_null_success = true;
    error_is(owner->open(), Code::ok(), "invalid native success without stream", AAUDIO_OK);
    control.open_null_success = false;
    config.format = NativeAudio::Format::invalid();
    const auto setters = control.setters;
    error_is(owner->configure(config), Code::invalid_format(), "explicit invalid format rejected before mutation");
    check(control.setters == setters, "invalid format never changes native builder settings");
    config.format = NativeAudio::Format::unspecified();
    check(owner->configure(config).has_value() && native->format == AAUDIO_FORMAT_UNSPECIFIED,
          "explicit backend unspecified format selects the native default");
    config.format = NativeAudio::Format::signed_i16();
    control.forced_format = 99;
    control.forced_performance = 99;
    const auto closed = control.closes;
    {
        auto future = owner->open();
        if (!check(future.has_value(), "future backend categories do not prevent acquisition")) return;
        auto properties = (*future)->properties();
        if (!check(properties.has_value(), "future backend categories remain queryable")) return;
        check(properties->format != NativeAudio::Format::signed_i16() &&
              properties->format != NativeAudio::Format::float32() &&
              properties->performance_mode != NativeAudio::PerformanceMode::none(),
              "unrecognized backend values are retained without substitution");
        auto unsupported = config;
        unsupported.format = properties->format;
        const auto before_invalid = control.setters;
        error_is(owner->configure(unsupported), Code::invalid_format(), "unknown explicit PCM request rejected");
        check(control.setters == before_invalid, "unsupported format is rejected before all setters");
        alignas(float) std::array<std::byte, 8> samples{};
        const auto reads = control.reads;
        error_is((*future)->read(samples, 1, 0ns), Code::invalid_format(), "unknown actual PCM format remains unsafe for I/O");
        check(control.reads == reads, "unknown PCM layout never enters native I/O");
        fixture::live_stream()->format = 100;
        fixture::live_stream()->performance = 100;
        auto other = (*future)->properties();
        check(other && other->format != properties->format &&
              other->performance_mode != properties->performance_mode,
              "distinct unknown backend categories retain distinct identities");
    }
    check(control.closes == closed + 1, "future-mode stream retains normal owning cleanup");
    control.forced_format = -1;
    control.forced_performance = -1;
    control.forced_rate = 0;
    error_is(owner->open(), Code::internal(), "invalid actual sample rate rejects the acquired stream");
    check(control.closes == closed + 2, "invalid actual sample rate releases the acquired stream");
    control.forced_rate = -1;
    control.forced_channels = 0;
    error_is(owner->open(), Code::internal(), "invalid actual channel count rejects the acquired stream");
    check(control.closes == closed + 3, "invalid actual channel count releases the acquired stream");
    control.forced_channels = -1;
    check(owner->configure(config).has_value(), "configure actual properties case");
    auto opened = owner->open();
    if (!check(opened.has_value(), "open negotiated properties stream")) return;
    auto properties = (*opened)->properties();
    if (!check(properties.has_value(), "query negotiated properties")) return;
    check(properties->direction == NativeAudio::Direction::capture() && properties->format == NativeAudio::Format::signed_i16(), "actual format/direction reported");
    check(properties->device_id == 19 && properties->sharing_mode == NativeAudio::SharingMode::shared() && properties->buffer_capacity_frames == 192, "actual device/sharing/capacity override requests");
    check(properties->sample_rate_hz == 44100 && properties->channel_count == 1 && properties->frames_per_burst == 64 && properties->buffer_size_frames == 128 && properties->xrun_count == 7, "all queried properties forwarded");
}

void transfers() noexcept {
    fixture::reset();
    Config config;
    config.format = NativeAudio::Format::float32();
    config.channel_count = 2;
    alignas(float) std::array<std::byte, 64> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<std::byte>(i);
    {
        auto owner = stream(config);
        check(owner->write(bytes, 4, 12ms) == 4, "full playback frame count returned");
        check(control.last_frames == 4 && control.last_timeout == 12000000, "native frame count and nanosecond duration forwarded");
        check(std::equal(bytes.begin(), bytes.begin() + 32, control.written.begin()), "output samples passed unchanged");
        control.io_result = 2;
        check(owner->write(bytes, 4, 0ns) == 2, "partial playback is successful count");
        control.io_result = 0;
        check(owner->write(bytes, 4, 1ms) == 0, "zero transfer after timeout remains success");
        const auto calls = control.writes;
        check(owner->write({}, 0, 0ns) == 0 && control.writes == calls, "zero frames is safe without a nonnull buffer");
        error_is(owner->write(bytes, -1, 0ns), Code::illegal_argument(), "negative frame count rejected");
        error_is(owner->write(bytes, 1, -1ns), Code::illegal_argument(), "negative timeout rejected");
        error_is(owner->write(std::span(bytes).first(7), 1, 0ns), Code::illegal_argument(), "short byte span rejected");
        error_is(owner->write(std::span(bytes).subspan(1), 1, 0ns), Code::illegal_argument(), "misaligned float sample rejected");
        error_is(owner->write(bytes, std::numeric_limits<std::int32_t>::max(), 0ns), Code::illegal_argument(), "large frame count cannot overflow buffer bound");
        error_is(owner->read(bytes, 1, 0ns), Code::invalid_state(), "read on playback rejected");
        check(control.writes == calls && control.reads == 0, "invalid transfers never reach native I/O");
        const std::array errors{
            std::pair{AAUDIO_ERROR_DISCONNECTED, Code::disconnected()},
            std::pair{AAUDIO_ERROR_TIMEOUT, Code::timeout()},
            std::pair{AAUDIO_ERROR_WOULD_BLOCK, Code::would_block()},
            std::pair{AAUDIO_ERROR_INVALID_STATE, Code::invalid_state()},
            std::pair{AAUDIO_ERROR_INVALID_FORMAT, Code::invalid_format()}};
        for (const auto& [status, code] : errors) {
            control.io_result = status;
            error_is(owner->write(bytes, 4, 0ns), code, "native transfer status retained directly", status);
        }
        control.io_result = -123456;
        const auto unknown = owner->write(bytes, 4, 0ns);
        check(!unknown && unknown.error().code.native_code() == -123456,
              "unknown native transfer failure retains its exact backend status");
        control.io_result = 5;
        error_is(owner->write(bytes, 4, 0ns), Code::internal(), "impossible native frame count rejected", AAUDIO_ERROR_INTERNAL);
        auto* native = fixture::live_stream();
        native->channels = std::numeric_limits<std::int32_t>::max();
        error_is(owner->write(bytes, 1, 0ns), Code::illegal_argument(), "huge native channel count remains bounded");
        native->channels = 0;
        error_is(owner->write(bytes, 1, 0ns), Code::internal(), "invalid native channel count rejected");
        native->channels = 2;
        native->format = 99;
        error_is(owner->write(bytes, 1, 0ns), Code::invalid_format(), "unsupported sample format never reaches I/O");
        native->format = AAUDIO_FORMAT_PCM_FLOAT;
        auto properties = owner->properties();
        check(properties && properties->frames_written == 6, "actual cumulative written frames reported");
    }
    control.io_result = 2;
    config.direction = NativeAudio::Direction::capture();
    {
        auto owner = stream(config);
        bytes.fill(std::byte{0x11});
        check(owner->read(bytes, 4, 7ns) == 2, "partial capture frame count returned");
        check(std::all_of(bytes.begin(), bytes.begin() + 16, [](std::byte value) noexcept { return value == std::byte{0x5a}; }), "only received input frames changed");
        check(std::all_of(bytes.begin() + 16, bytes.end(), [](std::byte value) noexcept { return value == std::byte{0x11}; }), "unreceived tail is not fabricated or padded");
        error_is(owner->write(bytes, 1, 0ns), Code::invalid_state(), "write on capture rejected");
        error_is(owner->request_pause(), Code::unimplemented(), "capture pause exposes native unsupported", AAUDIO_ERROR_UNIMPLEMENTED);
        error_is(owner->request_flush(), Code::unimplemented(), "capture flush exposes native unsupported", AAUDIO_ERROR_UNIMPLEMENTED);
        auto properties = owner->properties();
        check(properties && properties->frames_read == 2, "actual cumulative read frames reported");
    }
    control.io_result = -1;
    for (const auto& [format, native_format, sample_size] : std::array{
        std::tuple{NativeAudio::Format::signed_i16(), AAUDIO_FORMAT_PCM_I16, std::size_t{2}},
        std::tuple{NativeAudio::Format::float32(), AAUDIO_FORMAT_PCM_FLOAT, std::size_t{4}},
        std::tuple{NativeAudio::Format::packed_i24(), AAUDIO_FORMAT_PCM_I24_PACKED, std::size_t{3}},
        std::tuple{NativeAudio::Format::signed_i32(), AAUDIO_FORMAT_PCM_I32, std::size_t{4}}}) {
        config.direction = NativeAudio::Direction::playback();
        config.channel_count = 1;
        config.format = format;
        auto owner = stream(config);
        check(fixture::live_stream()->format == native_format, "backend PCM format forwarding");
        check(owner->write(std::span(bytes).first(sample_size), 1, 0ns) == 1, "exact one-frame storage accepted");
        error_is(owner->write(std::span(bytes).first(sample_size - 1), 1, 0ns), Code::illegal_argument(), "one-byte-short frame rejected");
        if (sample_size == 3) check(owner->write(std::span(bytes).subspan(1, 3), 1, 0ns) == 1, "packed 24-bit data requires byte alignment only");
    }
    fixture::reset();
}

void states_and_timestamps() noexcept {
    auto owner = stream();
    check(owner->state() == NativeAudio::State::open(), "initial stream state");
    error_is(owner->timestamp(NativeAudio::Clock::monotonic()), Code::invalid_state(), "startup timestamp can be unavailable", AAUDIO_ERROR_INVALID_STATE);
    check(owner->request_start().has_value() && owner->state() == NativeAudio::State::starting(), "start success does not invent started state");
    check(owner->wait_for_state_change(NativeAudio::State::starting(), 3ms) == NativeAudio::State::started(), "wait returns native changed state");
    check(control.last_wait_input == AAUDIO_STREAM_STATE_STARTING && control.last_timeout == 3000000, "wait avoids input state and preserves deadline");
    for (const auto& [clock, native_clock] : std::array{
        std::pair{NativeAudio::Clock::monotonic(), CLOCK_MONOTONIC},
        std::pair{NativeAudio::Clock::boottime(), CLOCK_BOOTTIME}}) {
        auto timestamp = owner->timestamp(clock);
        check(timestamp && timestamp->frame_position == 1234 && timestamp->time_nanoseconds == 987654321, "timestamp fields forwarded unchanged");
        check(control.last_clock == native_clock, "timestamp clock selection forwarded");
    }
    control.timestamp_result = AAUDIO_ERROR_UNAVAILABLE;
    error_is(owner->timestamp(NativeAudio::Clock::monotonic()), Code::unavailable(), "timestamp failure stays recoverable", AAUDIO_ERROR_UNAVAILABLE);
    control.timestamp_result = AAUDIO_OK;
    check(owner->request_pause().has_value() && owner->state() == NativeAudio::State::pausing(), "pause exposes asynchronous state");
    control.wait_result = AAUDIO_ERROR_TIMEOUT;
    control.next_state = AAUDIO_STREAM_STATE_PAUSING;
    error_is(owner->wait_for_state_change(NativeAudio::State::pausing(), 2ms), Code::timeout(), "wait timeout does not report completion", AAUDIO_ERROR_TIMEOUT);
    check(owner->state() == NativeAudio::State::pausing(), "state remains available after timeout");
    const auto waits = control.waits;
    error_is(owner->wait_for_state_change(NativeAudio::State::pausing(), -1ns), Code::illegal_argument(), "negative state wait rejected");
    check(control.waits == waits, "invalid timeout does not enter native wait");
    control.wait_result = AAUDIO_OK;
    control.next_state = 999;
    const auto future_state = owner->wait_for_state_change(NativeAudio::State::pausing(), 0ns);
    check(future_state && *future_state != NativeAudio::State::unknown(), "future backend state retains its own typed identity");
    const auto current_state = owner->state();
    check(current_state && future_state && *current_state == *future_state,
          "state query preserves the exact future value returned by the wait");
    if (future_state) {
        control.next_state = 1000;
        const auto newer_state = owner->wait_for_state_change(*future_state, 0ns);
        check(newer_state && *newer_state != *future_state && control.last_wait_input == 999,
              "an unknown backend state can be passed back unchanged and distinct future states stay distinct");
    }
    check(owner->request_flush().has_value() && owner->state() == NativeAudio::State::flushing(), "flush forwards request");
    check(owner->request_stop().has_value() && owner->state() == NativeAudio::State::stopping(), "stop forwards request");
    control.request_result = AAUDIO_ERROR_DISCONNECTED;
    error_is(owner->request_start(), Code::disconnected(), "disconnection remains typed", AAUDIO_ERROR_DISCONNECTED);
    control.request_result = AAUDIO_OK;
    check(owner->set_buffer_size_frames(256) == 192, "buffer size returns native clamp instead of request");
    check(owner->properties()->buffer_size_frames == 192, "actual updated size visible");
    const auto size_calls = control.sizes;
    error_is(owner->set_buffer_size_frames(0), Code::illegal_argument(), "invalid buffer size rejected");
    check(control.sizes == size_calls, "invalid size never reaches native API");
    control.size_result = AAUDIO_ERROR_INVALID_STATE;
    error_is(owner->set_buffer_size_frames(64), Code::invalid_state(), "native resize error preserved", AAUDIO_ERROR_INVALID_STATE);
}

void frontend_and_fatal_cleanup() noexcept {
    fixture::reset();
    {
        auto builder_result = FrontBuilder::create();
        if (!check(builder_result.has_value(), "frontend builder factory")) return;
        auto owner = std::move(*builder_result);
        Config config;
        auto (*format_factory)() noexcept = &NativeAudio::Format::signed_i16;
        config.format = format_factory();
        check(owner->configure(config).has_value(), "frontend configuration applies native setters");
        auto stream_result = owner->open();
        if (!check(stream_result.has_value(), "frontend stream factory")) return;
        auto audio = std::move(*stream_result);
        const auto borrowed = audio.get();
        auto borrowed_copy = borrowed;
        check(borrowed_copy.valid() && control.closes == 0, "frontend ordinary copies do not retain or release");
        check(borrowed.properties()->format == NativeAudio::Format::signed_i16(), "frontend properties retain backend values");
        alignas(std::int16_t) std::array<std::byte, 16> samples{};
        check(borrowed.write(samples, 4, 0ns) == 4, "frontend real backend I/O path");
        check(borrowed.request_start().has_value(), "frontend control forwarding");
        check(borrowed.wait_for_state_change(NativeAudio::State::starting(), 0ns) == NativeAudio::State::started(), "frontend state forwarding");
        check(borrowed.timestamp(NativeAudio::Clock::monotonic()).has_value(), "frontend timestamp forwarding");
        check(borrowed.set_buffer_size_frames(64) == 64, "frontend buffer control");
        auto detached = audio.detach();
        check(detached.close().has_value() && !detached.valid() && !audio->valid(), "frontend explicit ownership transfer and close");
        check(control.closes == 1, "frontend native close exactly once");
        auto (*runtime_factory)() noexcept = &Code::disconnected;
        check(runtime_factory() == Code::disconnected(), "closed factories remain runtime-callable");
    }
    check(control.deletes == 1 && control.closes == 1, "frontend owner cleanup count");
    fixture::reset();
    for (const bool builder_failure : {false, true}) {
        const auto child = fork();
        if (child == 0) {
            std::set_terminate([]() noexcept { std::_Exit(73); });
            if (builder_failure) {
                auto owner = builder();
                control.delete_result = AAUDIO_ERROR_INTERNAL;
                owner.reset();
            } else {
                auto owner = stream();
                control.close_result = AAUDIO_ERROR_INVALID_STATE;
                owner.reset();
            }
            std::_Exit(74);
        }
        if (!check(child > 0, "create isolated cleanup-failure probe")) continue;
        int status = 0;
        check(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 73,
              "unrecoverable native cleanup rejection terminates rather than leaking silently");
    }
}
} // namespace tests

int main() noexcept {
    tests::runtime_native_values();
    tests::thin_native_calls();
    tests::typed_native_statuses();
    tests::ownership();
    tests::configuration();
    tests::transfers();
    tests::states_and_timestamps();
    tests::frontend_and_fatal_cleanup();
    fixture::reset();
    std::printf("AAudio wrapper: %d checks, %d failures\n", fixture::checks, fixture::failures);
    return fixture::failures == 0 ? 0 : 1;
}
