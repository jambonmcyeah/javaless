#include <javaless/media/audio.hpp>
#include <javaless/backend/value_types.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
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
namespace types = jl::backend::media;
using NativeAudio = jl::backend::ndk::Audio;
using NativeBuilder = NativeAudio::StreamBuilder;
using NativeStream = NativeAudio::Stream;
using Audio = jl::media::Audio<>;
using FrontBuilder = Audio::StreamBuilder;
using FrontStream = Audio::Stream;
using Code = Audio::ErrorCode;
using Config = Audio::Configuration;

struct MissingProvider {};
// Declaration-only fixtures prove native operation shape independently of the
// frontend's configuration and closed public vocabulary.
struct BuilderShape {
    NativeBuilder view;
    void release() noexcept;
    bool valid() const noexcept;
    static std::expected<jl::owned<BuilderShape>, std::int32_t> create() noexcept;
    std::expected<jl::owned<NativeStream>, std::int32_t> open() const noexcept;
    void set_direction(std::int32_t) const noexcept;
    void set_format(std::int32_t) const noexcept;
    void set_sharing_mode(std::int32_t) const noexcept;
    void set_performance_mode(std::int32_t) const noexcept;
    void set_usage(std::int32_t) const noexcept;
    void set_content_type(std::int32_t) const noexcept;
    void set_input_preset(std::int32_t) const noexcept;
    void set_sample_rate(std::int32_t) const noexcept;
    void set_channel_count(std::int32_t) const noexcept;
    void set_device_id(std::int32_t) const noexcept;
    void set_buffer_capacity_frames(std::int32_t) const noexcept;
};
static_assert(types::StreamBuilder<BuilderShape, NativeStream>);
struct WrongErrorBuilder : BuilderShape {
    static std::expected<jl::owned<WrongErrorBuilder>, float> create() noexcept;
};
template<class Builder> struct ModuleShape : NativeAudio { using StreamBuilder = Builder; };
struct WrongErrorProvider { using Audio = ModuleShape<WrongErrorBuilder>; };
struct ThrowingBuilder : BuilderShape {
    static std::expected<jl::owned<ThrowingBuilder>, std::int32_t> create() noexcept;
    // Deliberate negative contract fixture.
    void set_format(std::int32_t) const noexcept(false);
};
struct ThrowingProvider { using Audio = ModuleShape<ThrowingBuilder>; };
struct MissingOpenBuilder : BuilderShape {
    static std::expected<jl::owned<MissingOpenBuilder>, std::int32_t> create() noexcept;
    std::expected<jl::owned<NativeStream>, std::int32_t> open() const noexcept = delete;
};
struct WrongNativeConstant : NativeAudio { static constexpr float format_i16 = 1; };
std::int32_t runtime_native_value(std::int32_t value) noexcept { return value; }
struct RuntimeNativeValues : NativeAudio {
    inline static const std::int32_t ok = runtime_native_value(NativeAudio::ok);
    inline static const std::int32_t direction_playback = runtime_native_value(NativeAudio::direction_playback);
    inline static const std::int32_t format_i16 = runtime_native_value(NativeAudio::format_i16);
    inline static const std::int32_t sharing_shared = runtime_native_value(NativeAudio::sharing_shared);
    inline static const std::int32_t performance_none = runtime_native_value(NativeAudio::performance_none);
    inline static const std::int32_t usage_game = runtime_native_value(NativeAudio::usage_game);
    inline static const std::int32_t content_music = runtime_native_value(NativeAudio::content_music);
    inline static const std::int32_t preset_generic = runtime_native_value(NativeAudio::preset_generic);
    inline static const std::int32_t state_open = runtime_native_value(NativeAudio::state_open);
    inline static const std::int32_t clock_monotonic = runtime_native_value(NativeAudio::clock_monotonic);
    inline static const std::int32_t error_disconnected = runtime_native_value(NativeAudio::error_disconnected);
};
struct RuntimeValueProvider { using Audio = RuntimeNativeValues; };
template<class T> concept CompileTimeFormat = requires {
    typename std::integral_constant<std::int32_t, T::format_i16>;
};
static_assert(!CompileTimeFormat<RuntimeNativeValues>);
struct WrongModuleStream : NativeAudio { using Stream = NativeBuilder; };
struct BuilderOnlyProvider { using Audio = NativeBuilder; };
static_assert(types::Audio<ModuleShape<BuilderShape>>);
static_assert(!types::AudioProvider<MissingProvider>);
static_assert(!types::AudioProvider<WrongErrorProvider>);
static_assert(!types::AudioProvider<ThrowingProvider>);
static_assert(!types::StreamBuilder<MissingOpenBuilder, NativeStream>);
static_assert(!types::Audio<WrongNativeConstant> && !types::Audio<WrongModuleStream>);
static_assert(types::Audio<RuntimeNativeValues> && types::AudioProvider<RuntimeValueProvider>);
static_assert(!types::AudioProvider<BuilderOnlyProvider>);
static_assert(jl::Reference<NativeBuilder> && jl::Reference<NativeStream>);
static_assert(jl::Reference<FrontBuilder> && jl::Reference<FrontStream>);
static_assert(!std::same_as<FrontBuilder, NativeBuilder> && !std::same_as<FrontStream, NativeStream>);
static_assert(!std::is_copy_constructible_v<jl::owned<NativeBuilder>>);
static_assert(!std::is_copy_constructible_v<jl::owned<NativeStream>>);
static_assert(!std::is_copy_constructible_v<jl::owned<FrontStream>>);
static_assert(sizeof(FrontBuilder) == sizeof(AAudioStreamBuilder*));
static_assert(sizeof(FrontStream) == sizeof(AAudioStream*));
static_assert(sizeof(jl::owned<FrontStream>) == sizeof(AAudioStream*));
static_assert(std::same_as<decltype(Config{}.direction), Audio::Direction>);
static_assert(std::same_as<decltype(Config{}.format), std::optional<Audio::Format>>);
static_assert(std::same_as<decltype(std::declval<Audio::Properties>().format), Audio::Format>);
static_assert(std::same_as<decltype(std::declval<Audio::Error>().code), Audio::ErrorCode>);
static_assert(jl::backend::ClosedCode<Code>);
static_assert(jl::backend::ClosedCode<Audio::State> && jl::backend::ClosedCode<Audio::Format>);
static_assert(!std::is_default_constructible_v<Code> && !std::is_constructible_v<Code, int>);

template<class T> concept ReexportsCodes = requires { typename T::Format; } ||
    requires { typename T::Direction; } || requires { typename T::ErrorCode; } ||
    requires { typename T::State; } || requires { typename T::Code; };
template<class T> concept ReexportsRecords = requires { typename T::Configuration; } ||
    requires { typename T::Properties; } || requires { typename T::Error; };
static_assert(!ReexportsCodes<Config> && !ReexportsCodes<Audio::Properties>);
static_assert(!ReexportsCodes<Audio::Error> && !ReexportsCodes<FrontStream> && !ReexportsCodes<FrontBuilder>);
static_assert(!ReexportsRecords<FrontStream> && !ReexportsRecords<FrontBuilder>);
static_assert(!ReexportsRecords<NativeAudio> && !ReexportsRecords<NativeStream> && !ReexportsRecords<NativeBuilder>);

template<class T>
bool error_is(const std::expected<T, Audio::Error>& result, Code code,
              const char* label, std::optional<std::int32_t> native = std::nullopt) noexcept {
    if (!check(!result, label)) return false;
    check(result.error().code == code, label);
    check(!result.error().operation.empty() && !result.error().message().empty(), "error diagnostics retained");
    if (native) check(result.error().native_code == *native, "exact native status retained");
    return true;
}

jl::owned<FrontBuilder> builder() noexcept {
    auto result = FrontBuilder::create();
    if (!check(result.has_value(), "create test builder")) std::abort();
    return std::move(*result);
}

jl::owned<FrontStream> stream(const Config& config = {}) noexcept {
    auto owner = builder();
    if (!check(owner->configure(config).has_value(), "configure test builder")) std::abort();
    auto result = owner->open();
    if (!check(result.has_value(), "open test stream")) std::abort();
    return std::move(*result);
}

void runtime_native_values() noexcept {
    fixture::reset();
    using RuntimeAudio = jl::media::Audio<RuntimeValueProvider>;
    {
        auto result = RuntimeAudio::StreamBuilder::create();
        if (!check(result.has_value(), "runtime-value provider creates a frontend builder")) return;
        auto builder = std::move(*result);
        RuntimeAudio::Configuration config;
        config.format = RuntimeAudio::Format::signed_i16();
        config.usage = RuntimeAudio::Usage::game();
        config.channel_count = 1;
        check(builder->configure(config).has_value(), "runtime native values encode a complete configuration");
        check(fixture::live_builder()->format == AAUDIO_FORMAT_PCM_I16 &&
              fixture::live_builder()->usage == AAUDIO_USAGE_GAME,
              "runtime mapping preserves native format and usage");
        auto opened = builder->open();
        if (!check(opened.has_value(), "runtime-value provider opens and validates actual properties")) return;
        auto stream = std::move(*opened);
        auto properties = stream->properties();
        check(properties && properties->format == RuntimeAudio::Format::signed_i16() &&
              properties->direction == RuntimeAudio::Direction::playback(),
              "runtime values decode into frontend properties");
        check(stream->state() == RuntimeAudio::State::open(), "runtime native state decodes");
        check(stream->request_start().has_value(), "runtime success status is accepted");
        check(stream->wait_for_state_change(RuntimeAudio::State::open(), 0ns) == RuntimeAudio::State::started(),
              "runtime native states encode and decode around a wait");
        check(stream->timestamp(RuntimeAudio::Clock::monotonic()).has_value() && control.last_clock == CLOCK_MONOTONIC,
              "runtime native clock encodes for timestamp query");
        alignas(std::int16_t) std::array<std::byte, 4> samples{};
        check(stream->write(samples, 2, 0ns) == 2, "runtime sample format participates in transfer validation");
        control.request_result = AAUDIO_ERROR_DISCONNECTED;
        auto failed = stream->request_start();
        check(!failed && failed.error().code == RuntimeAudio::ErrorCode::disconnected() &&
              failed.error().native_code == AAUDIO_ERROR_DISCONNECTED,
              "runtime native error value maps without constant evaluation");
        control.request_result = AAUDIO_OK;
    }
    check(control.deletes == 1 && control.closes == 1, "runtime-value provider retains exact ownership cleanup");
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
        struct Setter {
            void (NativeBuilder::*call)(std::int32_t) const noexcept;
            std::int32_t value;
            std::int32_t AAudioStreamBuilder::*field;
        };
        const std::array setters{
            Setter{&NativeBuilder::set_direction, AAUDIO_DIRECTION_OUTPUT, &AAudioStreamBuilder::direction},
            Setter{&NativeBuilder::set_format, AAUDIO_FORMAT_PCM_I16, &AAudioStreamBuilder::format},
            Setter{&NativeBuilder::set_sharing_mode, AAUDIO_SHARING_MODE_EXCLUSIVE, &AAudioStreamBuilder::sharing},
            Setter{&NativeBuilder::set_performance_mode, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY, &AAudioStreamBuilder::performance},
            Setter{&NativeBuilder::set_usage, AAUDIO_USAGE_GAME, &AAudioStreamBuilder::usage},
            Setter{&NativeBuilder::set_content_type, AAUDIO_CONTENT_TYPE_SPEECH, &AAudioStreamBuilder::content},
            Setter{&NativeBuilder::set_input_preset, AAUDIO_INPUT_PRESET_UNPROCESSED, &AAudioStreamBuilder::preset},
            // The backend forwards; only the frontend rejects this request.
            Setter{&NativeBuilder::set_sample_rate, -7, &AAudioStreamBuilder::rate},
            Setter{&NativeBuilder::set_channel_count, 1, &AAudioStreamBuilder::channels},
            Setter{&NativeBuilder::set_device_id, 3, &AAudioStreamBuilder::device},
            Setter{&NativeBuilder::set_buffer_capacity_frames, 256, &AAudioStreamBuilder::capacity}};
        for (const auto& setter : setters) {
            const auto calls = control.setters;
            (view.*setter.call)(setter.value);
            check(control.setters == calls + 1, "native setter makes exactly one C API call");
            check(view.native_handle()->*setter.field == setter.value, "native setter forwards its exact argument");
        }
        control.forced_format = 99;
        auto opened = owner->open();
        if (!check(opened.has_value(), "native open does not apply frontend PCM policy")) return;
        auto stream = std::move(*opened);
        check(stream->format() == 99 && stream->sample_rate() == -7, "native properties are unclassified native values");
        control.request_result = AAUDIO_ERROR_DISCONNECTED;
        const auto calls = control.controls;
        check(stream->request_start() == AAUDIO_ERROR_DISCONNECTED && control.controls == calls + 1,
              "native control forwards one call and exact status");
        control.request_result = AAUDIO_OK;
        control.wait_result = AAUDIO_ERROR_TIMEOUT;
        std::int32_t next = AAUDIO_STREAM_STATE_UNKNOWN;
        check(stream->wait_for_state_change(AAUDIO_STREAM_STATE_OPEN, next, 41) == AAUDIO_ERROR_TIMEOUT,
              "native state wait preserves native timeout status");
        check(control.last_wait_input == AAUDIO_STREAM_STATE_OPEN && control.last_timeout == 41,
              "native state wait forwards input state and nanoseconds");
    }
    check(control.deletes == 1 && control.closes == 1, "native owner cleanup remains exact");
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
        error_is(empty_stream.timestamp(Audio::Clock::monotonic()), Code::invalid_state(), "empty timestamp");
        error_is(empty_stream.wait_for_state_change(Audio::State::open(), 0ns), Code::invalid_state(), "empty wait");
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
    error_is(FrontBuilder::create(), Code::unavailable(), "native create error", AAUDIO_ERROR_NO_MEMORY);
    control.create_result = AAUDIO_OK;
    control.create_null_success = true;
    error_is(FrontBuilder::create(), Code::platform_error(), "invalid native success without builder");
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
        second = jl::owned<FrontStream>::adopt(detached);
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
    config.direction = Audio::Direction::capture();
    config.format = Audio::Format::signed_i16();
    config.sharing_mode = Audio::SharingMode::exclusive();
    config.performance_mode = Audio::PerformanceMode::low_latency();
    config.usage = Audio::Usage::game();
    config.content_type = Audio::ContentType::speech();
    config.input_preset = Audio::InputPreset::unprocessed();
    config.sample_rate_hz = 44100;
    config.channel_count = 1;
    config.device_id = 7;
    config.buffer_capacity_frames = 256;
    check(owner->configure(config).has_value(), "all requested configuration fields accepted");
    const auto* native = fixture::live_builder();
    check(native->direction == AAUDIO_DIRECTION_INPUT && native->format == AAUDIO_FORMAT_PCM_I16, "direction and sample format map by meaning");
    check(native->sharing == AAUDIO_SHARING_MODE_EXCLUSIVE && native->performance == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY, "sharing/performance map by meaning");
    check(native->usage == AAUDIO_USAGE_GAME && native->content == AAUDIO_CONTENT_TYPE_SPEECH && native->preset == AAUDIO_INPUT_PRESET_UNPROCESSED, "usage/content/preset forwarded");
    check(native->rate == 44100 && native->channels == 1 && native->device == 7 && native->capacity == 256, "numeric requests forwarded");
    const auto before = *native;
    const auto setters_before = control.setters;
    const std::array numeric_fields{&Config::sample_rate_hz, &Config::channel_count, &Config::device_id, &Config::buffer_capacity_frames};
    for (const auto field : numeric_fields) {
        for (const auto bad : {0, -1}) {
            auto invalid = config;
            invalid.*field = bad;
            invalid.direction = Audio::Direction::playback();
            error_is(owner->configure(invalid), Code::invalid_argument(), "invalid numeric request rejected before mutation", 0);
            check(control.setters == setters_before && native->direction == before.direction && native->rate == before.rate, "rejected configure is atomic");
        }
    }
    check(owner->configure({}).has_value(), "configuration can be reset for builder reuse");
    check(native->rate == 0 && native->channels == 0 && native->device == 0 && native->capacity == 0 && native->format == 0, "nullopt clears all prior optional requests");
    control.open_result = AAUDIO_ERROR_UNAVAILABLE;
    error_is(owner->open(), Code::unavailable(), "open failure preserved", AAUDIO_ERROR_UNAVAILABLE);
    control.open_result = AAUDIO_OK;
    control.open_null_success = true;
    error_is(owner->open(), Code::platform_error(), "invalid native success without stream");
    control.open_null_success = false;
    control.forced_format = 99;
    const auto closed = control.closes;
    error_is(owner->open(), Code::not_supported(), "unsupported negotiated format rejected");
    check(control.closes == closed + 1, "unsupported stream closed before returning failure");
    control.forced_format = -1;
    control.forced_performance = 99;
    error_is(owner->open(), Code::not_supported(), "unsupported negotiated performance rejected");
    check(control.closes == closed + 2, "unsupported mode also releases stream");
    control.forced_performance = -1;
    check(owner->configure(config).has_value(), "configure actual properties case");
    auto opened = owner->open();
    if (!check(opened.has_value(), "open negotiated properties stream")) return;
    auto properties = (*opened)->properties();
    if (!check(properties.has_value(), "query negotiated properties")) return;
    check(properties->direction == Audio::Direction::capture() && properties->format == Audio::Format::signed_i16(), "actual format/direction reported");
    check(properties->device_id == 19 && properties->sharing_mode == Audio::SharingMode::shared() && properties->buffer_capacity_frames == 192, "actual device/sharing/capacity override requests");
    check(properties->sample_rate_hz == 44100 && properties->channel_count == 1 && properties->frames_per_burst == 64 && properties->buffer_size_frames == 128 && properties->xrun_count == 7, "all queried properties forwarded");
}

void transfers() noexcept {
    fixture::reset();
    Config config;
    config.format = Audio::Format::float32();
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
        error_is(owner->write(bytes, -1, 0ns), Code::invalid_argument(), "negative frame count rejected");
        error_is(owner->write(bytes, 1, -1ns), Code::invalid_argument(), "negative timeout rejected");
        error_is(owner->write(std::span(bytes).first(7), 1, 0ns), Code::invalid_argument(), "short byte span rejected");
        error_is(owner->write(std::span(bytes).subspan(1), 1, 0ns), Code::invalid_argument(), "misaligned float sample rejected");
        error_is(owner->write(bytes, std::numeric_limits<std::int32_t>::max(), 0ns), Code::invalid_argument(), "large frame count cannot overflow buffer bound");
        error_is(owner->read(bytes, 1, 0ns), Code::invalid_state(), "read on playback rejected");
        check(control.writes == calls && control.reads == 0, "invalid transfers never reach native I/O");
        const std::array errors{
            std::pair{AAUDIO_ERROR_DISCONNECTED, Code::disconnected()},
            std::pair{AAUDIO_ERROR_TIMEOUT, Code::timed_out()},
            std::pair{AAUDIO_ERROR_WOULD_BLOCK, Code::unavailable()},
            std::pair{AAUDIO_ERROR_INVALID_STATE, Code::invalid_state()},
            std::pair{AAUDIO_ERROR_INVALID_FORMAT, Code::not_supported()},
            std::pair{-123456, Code::platform_error()}};
        for (const auto& [status, code] : errors) {
            control.io_result = status;
            error_is(owner->write(bytes, 4, 0ns), code, "native transfer failure classification", status);
        }
        control.io_result = 5;
        error_is(owner->write(bytes, 4, 0ns), Code::platform_error(), "impossible native frame count rejected", 5);
        auto* native = fixture::live_stream();
        native->channels = std::numeric_limits<std::int32_t>::max();
        error_is(owner->write(bytes, 1, 0ns), Code::invalid_argument(), "huge native channel count remains bounded");
        native->channels = 0;
        error_is(owner->write(bytes, 1, 0ns), Code::platform_error(), "invalid native channel count rejected");
        native->channels = 2;
        native->format = 99;
        error_is(owner->write(bytes, 1, 0ns), Code::not_supported(), "unsupported sample format never reaches I/O");
        native->format = AAUDIO_FORMAT_PCM_FLOAT;
        auto properties = owner->properties();
        check(properties && properties->frames_written == 6, "actual cumulative written frames reported");
    }
    control.io_result = 2;
    config.direction = Audio::Direction::capture();
    {
        auto owner = stream(config);
        bytes.fill(std::byte{0x11});
        check(owner->read(bytes, 4, 7ns) == 2, "partial capture frame count returned");
        check(std::all_of(bytes.begin(), bytes.begin() + 16, [](std::byte value) noexcept { return value == std::byte{0x5a}; }), "only received input frames changed");
        check(std::all_of(bytes.begin() + 16, bytes.end(), [](std::byte value) noexcept { return value == std::byte{0x11}; }), "unreceived tail is not fabricated or padded");
        error_is(owner->write(bytes, 1, 0ns), Code::invalid_state(), "write on capture rejected");
        error_is(owner->request_pause(), Code::not_supported(), "capture pause exposes native unsupported", AAUDIO_ERROR_UNIMPLEMENTED);
        error_is(owner->request_flush(), Code::not_supported(), "capture flush exposes native unsupported", AAUDIO_ERROR_UNIMPLEMENTED);
        auto properties = owner->properties();
        check(properties && properties->frames_read == 2, "actual cumulative read frames reported");
    }
    control.io_result = -1;
    for (const auto& [format, native_format, sample_size] : std::array{
        std::tuple{Audio::Format::signed_i16(), AAUDIO_FORMAT_PCM_I16, std::size_t{2}},
        std::tuple{Audio::Format::float32(), AAUDIO_FORMAT_PCM_FLOAT, std::size_t{4}},
        std::tuple{Audio::Format::packed_i24(), AAUDIO_FORMAT_PCM_I24_PACKED, std::size_t{3}},
        std::tuple{Audio::Format::signed_i32(), AAUDIO_FORMAT_PCM_I32, std::size_t{4}}}) {
        config.direction = Audio::Direction::playback();
        config.channel_count = 1;
        config.format = format;
        auto owner = stream(config);
        check(fixture::live_stream()->format == native_format, "PCM format mapping");
        check(owner->write(std::span(bytes).first(sample_size), 1, 0ns) == 1, "exact one-frame storage accepted");
        error_is(owner->write(std::span(bytes).first(sample_size - 1), 1, 0ns), Code::invalid_argument(), "one-byte-short frame rejected");
        if (sample_size == 3) check(owner->write(std::span(bytes).subspan(1, 3), 1, 0ns) == 1, "packed 24-bit data requires byte alignment only");
    }
    fixture::reset();
}

void states_and_timestamps() noexcept {
    auto owner = stream();
    check(owner->state() == Audio::State::open(), "initial stream state");
    error_is(owner->timestamp(Audio::Clock::monotonic()), Code::invalid_state(), "startup timestamp can be unavailable", AAUDIO_ERROR_INVALID_STATE);
    check(owner->request_start().has_value() && owner->state() == Audio::State::starting(), "start success does not invent started state");
    check(owner->wait_for_state_change(Audio::State::starting(), 3ms) == Audio::State::started(), "wait returns native changed state");
    check(control.last_wait_input == AAUDIO_STREAM_STATE_STARTING && control.last_timeout == 3000000, "wait avoids input state and preserves deadline");
    for (const auto& [clock, native_clock] : std::array{
        std::pair{Audio::Clock::monotonic(), CLOCK_MONOTONIC},
        std::pair{Audio::Clock::boottime(), CLOCK_BOOTTIME}}) {
        auto timestamp = owner->timestamp(clock);
        check(timestamp && timestamp->frame_position == 1234 && timestamp->time_nanoseconds == 987654321, "timestamp fields forwarded unchanged");
        check(control.last_clock == native_clock, "timestamp clock selection forwarded");
    }
    control.timestamp_result = AAUDIO_ERROR_UNAVAILABLE;
    error_is(owner->timestamp(Audio::Clock::monotonic()), Code::unavailable(), "timestamp failure stays recoverable", AAUDIO_ERROR_UNAVAILABLE);
    control.timestamp_result = AAUDIO_OK;
    check(owner->request_pause().has_value() && owner->state() == Audio::State::pausing(), "pause exposes asynchronous state");
    control.wait_result = AAUDIO_ERROR_TIMEOUT;
    control.next_state = AAUDIO_STREAM_STATE_PAUSING;
    error_is(owner->wait_for_state_change(Audio::State::pausing(), 2ms), Code::timed_out(), "wait timeout does not report completion", AAUDIO_ERROR_TIMEOUT);
    check(owner->state() == Audio::State::pausing(), "state remains available after timeout");
    const auto waits = control.waits;
    error_is(owner->wait_for_state_change(Audio::State::pausing(), -1ns), Code::invalid_argument(), "negative state wait rejected");
    check(control.waits == waits, "invalid timeout does not enter native wait");
    control.wait_result = AAUDIO_OK;
    control.next_state = 999;
    error_is(owner->wait_for_state_change(Audio::State::pausing(), 0ns), Code::not_supported(), "unknown future state reported honestly");
    error_is(owner->state(), Code::not_supported(), "unknown current state reported honestly");
    check(owner->request_flush().has_value() && owner->state() == Audio::State::flushing(), "flush forwards request");
    check(owner->request_stop().has_value() && owner->state() == Audio::State::stopping(), "stop forwards request");
    control.request_result = AAUDIO_ERROR_DISCONNECTED;
    error_is(owner->request_start(), Code::disconnected(), "disconnection remains typed", AAUDIO_ERROR_DISCONNECTED);
    control.request_result = AAUDIO_OK;
    check(owner->set_buffer_size_frames(256) == 192, "buffer size returns native clamp instead of request");
    check(owner->properties()->buffer_size_frames == 192, "actual updated size visible");
    const auto size_calls = control.sizes;
    error_is(owner->set_buffer_size_frames(0), Code::invalid_argument(), "invalid buffer size rejected");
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
        auto (*format_factory)() noexcept = &Audio::Format::signed_i16;
        config.format = format_factory();
        check(owner->configure(config).has_value(), "frontend configuration applies native setters");
        auto stream_result = owner->open();
        if (!check(stream_result.has_value(), "frontend stream factory")) return;
        auto audio = std::move(*stream_result);
        const auto borrowed = audio.get();
        auto borrowed_copy = borrowed;
        check(borrowed_copy.valid() && control.closes == 0, "frontend ordinary copies do not retain or release");
        check(borrowed.properties()->format == Audio::Format::signed_i16(), "frontend properties decode native values");
        alignas(std::int16_t) std::array<std::byte, 16> samples{};
        check(borrowed.write(samples, 4, 0ns) == 4, "frontend real backend I/O path");
        check(borrowed.request_start().has_value(), "frontend control forwarding");
        check(borrowed.wait_for_state_change(Audio::State::starting(), 0ns) == Audio::State::started(), "frontend state forwarding");
        check(borrowed.timestamp(Audio::Clock::monotonic()).has_value(), "frontend timestamp forwarding");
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
    tests::ownership();
    tests::configuration();
    tests::transfers();
    tests::states_and_timestamps();
    tests::frontend_and_fatal_cleanup();
    fixture::reset();
    std::printf("AAudio wrapper: %d checks, %d failures\n", fixture::checks, fixture::failures);
    return fixture::failures == 0 ? 0 : 1;
}
