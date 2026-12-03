#include <javaless/backend/ndk/media/audio.hpp>

#include <array>
#include <exception>
#include <limits>
#include <optional>
#include <utility>

namespace jl::backend::ndk {
namespace {
using Error = media::AudioError;
using Code = media::AudioErrorCode;
using Status = std::expected<void, Error>;

template<class T>
using Result = std::expected<T, Error>;

[[nodiscard]] Error failure(Code code, std::string_view operation,
                            std::int32_t native_code = 0) noexcept {
    return {code, native_code, operation};
}

[[nodiscard]] Error native_failure(std::int32_t status, std::string_view operation) noexcept {
    auto code = Code::platform_error();
    switch (status) {
    case AAUDIO_ERROR_DISCONNECTED: code = Code::disconnected(); break;
    case AAUDIO_ERROR_ILLEGAL_ARGUMENT:
    case AAUDIO_ERROR_NULL:
    case AAUDIO_ERROR_OUT_OF_RANGE: code = Code::invalid_argument(); break;
    case AAUDIO_ERROR_INVALID_STATE:
    case AAUDIO_ERROR_INVALID_HANDLE: code = Code::invalid_state(); break;
    case AAUDIO_ERROR_UNIMPLEMENTED:
    case AAUDIO_ERROR_INVALID_FORMAT:
    case AAUDIO_ERROR_INVALID_RATE: code = Code::not_supported(); break;
    case AAUDIO_ERROR_TIMEOUT: code = Code::timed_out(); break;
    case AAUDIO_ERROR_UNAVAILABLE:
    case AAUDIO_ERROR_NO_FREE_HANDLES:
    case AAUDIO_ERROR_NO_MEMORY:
    case AAUDIO_ERROR_WOULD_BLOCK:
    case AAUDIO_ERROR_NO_SERVICE: code = Code::unavailable(); break;
    default: break;
    }
    return failure(code, operation, status);
}

[[nodiscard]] Status checked_status(std::int32_t status, std::string_view operation) noexcept {
    if (status != AAUDIO_OK) return std::unexpected(native_failure(status, operation));
    return {};
}

template<class Value, std::size_t N>
[[nodiscard]] constexpr std::int32_t encode(Value value,
        const std::array<std::pair<Value, std::int32_t>, N>& values) noexcept {
    for (const auto& [candidate, native] : values) if (candidate == value) return native;
    // Every constructible closed value is listed. A missing mapping is an
    // implementation invariant, not an ordinary native failure.
    std::terminate();
}

template<class Value, std::size_t N>
[[nodiscard]] constexpr std::optional<Value> decode(std::int32_t native,
        const std::array<std::pair<Value, std::int32_t>, N>& values) noexcept {
    for (const auto& [candidate, number] : values) if (number == native) return candidate;
    return std::nullopt;
}

constexpr std::array<std::pair<media::AudioDirection, std::int32_t>, 2> directions{{
    {media::AudioDirection::playback(), AAUDIO_DIRECTION_OUTPUT},
    {media::AudioDirection::capture(), AAUDIO_DIRECTION_INPUT},
}};

constexpr std::array<std::pair<media::AudioSampleFormat, std::int32_t>, 4> formats{{
    {media::AudioSampleFormat::signed_i16(), AAUDIO_FORMAT_PCM_I16},
    {media::AudioSampleFormat::float32(), AAUDIO_FORMAT_PCM_FLOAT},
    {media::AudioSampleFormat::packed_i24(), AAUDIO_FORMAT_PCM_I24_PACKED},
    {media::AudioSampleFormat::signed_i32(), AAUDIO_FORMAT_PCM_I32},
}};

constexpr std::array<std::pair<media::AudioSharingMode, std::int32_t>, 2> sharing_modes{{
    {media::AudioSharingMode::shared(), AAUDIO_SHARING_MODE_SHARED},
    {media::AudioSharingMode::exclusive(), AAUDIO_SHARING_MODE_EXCLUSIVE},
}};

constexpr std::array<std::pair<media::AudioPerformanceMode, std::int32_t>, 3> performance_modes{{
    {media::AudioPerformanceMode::none(), AAUDIO_PERFORMANCE_MODE_NONE},
    {media::AudioPerformanceMode::power_saving(), AAUDIO_PERFORMANCE_MODE_POWER_SAVING},
    {media::AudioPerformanceMode::low_latency(), AAUDIO_PERFORMANCE_MODE_LOW_LATENCY},
}};

constexpr std::array<std::pair<media::AudioUsage, std::int32_t>, 3> usages{{
    {media::AudioUsage::media(), AAUDIO_USAGE_MEDIA},
    {media::AudioUsage::game(), AAUDIO_USAGE_GAME},
    {media::AudioUsage::voice_communication(), AAUDIO_USAGE_VOICE_COMMUNICATION},
}};

constexpr std::array<std::pair<media::AudioContentType, std::int32_t>, 4> content_types{{
    {media::AudioContentType::speech(), AAUDIO_CONTENT_TYPE_SPEECH},
    {media::AudioContentType::music(), AAUDIO_CONTENT_TYPE_MUSIC},
    {media::AudioContentType::movie(), AAUDIO_CONTENT_TYPE_MOVIE},
    {media::AudioContentType::sonification(), AAUDIO_CONTENT_TYPE_SONIFICATION},
}};

constexpr std::array<std::pair<media::AudioInputPreset, std::int32_t>, 6> input_presets{{
    {media::AudioInputPreset::generic(), AAUDIO_INPUT_PRESET_GENERIC},
    {media::AudioInputPreset::camcorder(), AAUDIO_INPUT_PRESET_CAMCORDER},
    {media::AudioInputPreset::voice_recognition(), AAUDIO_INPUT_PRESET_VOICE_RECOGNITION},
    {media::AudioInputPreset::voice_communication(), AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION},
    {media::AudioInputPreset::unprocessed(), AAUDIO_INPUT_PRESET_UNPROCESSED},
    {media::AudioInputPreset::voice_performance(), AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE},
}};

constexpr std::array<std::pair<media::AudioState, std::int32_t>, 14> states{{
    {media::AudioState::uninitialized(), AAUDIO_STREAM_STATE_UNINITIALIZED},
    {media::AudioState::unknown(), AAUDIO_STREAM_STATE_UNKNOWN},
    {media::AudioState::open(), AAUDIO_STREAM_STATE_OPEN},
    {media::AudioState::starting(), AAUDIO_STREAM_STATE_STARTING},
    {media::AudioState::started(), AAUDIO_STREAM_STATE_STARTED},
    {media::AudioState::pausing(), AAUDIO_STREAM_STATE_PAUSING},
    {media::AudioState::paused(), AAUDIO_STREAM_STATE_PAUSED},
    {media::AudioState::flushing(), AAUDIO_STREAM_STATE_FLUSHING},
    {media::AudioState::flushed(), AAUDIO_STREAM_STATE_FLUSHED},
    {media::AudioState::stopping(), AAUDIO_STREAM_STATE_STOPPING},
    {media::AudioState::stopped(), AAUDIO_STREAM_STATE_STOPPED},
    {media::AudioState::closing(), AAUDIO_STREAM_STATE_CLOSING},
    {media::AudioState::closed(), AAUDIO_STREAM_STATE_CLOSED},
    {media::AudioState::disconnected(), AAUDIO_STREAM_STATE_DISCONNECTED},
}};

constexpr std::array<std::pair<media::AudioClock, std::int32_t>, 2> clocks{{
    {media::AudioClock::monotonic(), CLOCK_MONOTONIC},
    {media::AudioClock::boottime(), CLOCK_BOOTTIME},
}};

[[nodiscard]] bool positive_or_default(std::optional<std::int32_t> value) noexcept {
    return !value || *value > 0;
}

[[nodiscard]] Status validate_transfer(AAudioStream* stream, const void* data,
        std::size_t size, std::int32_t frames, std::chrono::nanoseconds timeout,
        std::int32_t direction, std::string_view operation) noexcept {
    if (!stream) return std::unexpected(failure(Code::invalid_state(), operation));
    if (frames < 0 || timeout.count() < 0)
        return std::unexpected(failure(Code::invalid_argument(), operation));
    if (AAudioStream_getDirection(stream) != direction)
        return std::unexpected(failure(Code::invalid_state(), operation));
    if (frames == 0) return {};

    const auto channels = AAudioStream_getChannelCount(stream);
    if (channels <= 0) return std::unexpected(failure(Code::platform_error(), operation));
    std::size_t bytes_per_sample = 0;
    std::size_t alignment = 1;
    switch (AAudioStream_getFormat(stream)) {
    case AAUDIO_FORMAT_PCM_I16: bytes_per_sample = 2; alignment = alignof(std::int16_t); break;
    case AAUDIO_FORMAT_PCM_FLOAT: bytes_per_sample = 4; alignment = alignof(float); break;
    case AAUDIO_FORMAT_PCM_I24_PACKED: bytes_per_sample = 3; break;
    case AAUDIO_FORMAT_PCM_I32: bytes_per_sample = 4; alignment = alignof(std::int32_t); break;
    default: return std::unexpected(failure(Code::not_supported(), operation));
    }
    const auto channel_count = static_cast<std::size_t>(channels);
    if (channel_count > std::numeric_limits<std::size_t>::max() / bytes_per_sample)
        return std::unexpected(failure(Code::invalid_argument(), operation));
    const auto bytes_per_frame = channel_count * bytes_per_sample;
    if (!data || static_cast<std::size_t>(frames) > size / bytes_per_frame ||
        reinterpret_cast<std::uintptr_t>(data) % alignment != 0)
        return std::unexpected(failure(Code::invalid_argument(), operation));
    return {};
}

[[nodiscard]] Result<std::int32_t> transfer_result(std::int32_t status,
        std::int32_t requested, std::string_view operation) noexcept {
    if (status < 0) return std::unexpected(native_failure(status, operation));
    if (status > requested) return std::unexpected(failure(Code::platform_error(), operation, status));
    return status;
}
} // namespace

std::expected<owned<AudioStreamBuilder>, AudioStreamBuilder::Error> AudioStreamBuilder::create() noexcept {
    AAudioStreamBuilder* native = nullptr;
    const auto status = AAudio_createStreamBuilder(&native);
    if (status != AAUDIO_OK) return std::unexpected(native_failure(status, "create builder"));
    if (!native) return std::unexpected(failure(Code::platform_error(), "create builder"));
    return owned<AudioStreamBuilder>::adopt(AudioStreamBuilder{native});
}

void AudioStreamBuilder::release() noexcept {
    if (auto* native = std::exchange(builder_, nullptr)) {
        if (AAudioStreamBuilder_delete(native) != AAUDIO_OK) std::terminate();
    }
}

std::expected<void, AudioStreamBuilder::Error> AudioStreamBuilder::configure(
        const Configuration& config) const noexcept {
    if (!builder_) return std::unexpected(failure(Code::invalid_state(), "configure builder"));
    if (!positive_or_default(config.sample_rate_hz) || !positive_or_default(config.channel_count) ||
        !positive_or_default(config.device_id) || !positive_or_default(config.buffer_capacity_frames))
        return std::unexpected(failure(Code::invalid_argument(), "configure builder"));
    AAudioStreamBuilder_setDirection(builder_, encode(config.direction, directions));
    AAudioStreamBuilder_setFormat(builder_, config.format ? encode(*config.format, formats) : AAUDIO_FORMAT_UNSPECIFIED);
    AAudioStreamBuilder_setSharingMode(builder_, encode(config.sharing_mode, sharing_modes));
    AAudioStreamBuilder_setPerformanceMode(builder_, encode(config.performance_mode, performance_modes));
    AAudioStreamBuilder_setUsage(builder_, encode(config.usage, usages));
    AAudioStreamBuilder_setContentType(builder_, encode(config.content_type, content_types));
    AAudioStreamBuilder_setInputPreset(builder_, encode(config.input_preset, input_presets));
    AAudioStreamBuilder_setSampleRate(builder_, config.sample_rate_hz.value_or(AAUDIO_UNSPECIFIED));
    AAudioStreamBuilder_setChannelCount(builder_, config.channel_count.value_or(AAUDIO_UNSPECIFIED));
    AAudioStreamBuilder_setDeviceId(builder_, config.device_id.value_or(AAUDIO_UNSPECIFIED));
    AAudioStreamBuilder_setBufferCapacityInFrames(builder_, config.buffer_capacity_frames.value_or(AAUDIO_UNSPECIFIED));
    return {};
}

std::expected<owned<AudioStream>, AudioStreamBuilder::Error> AudioStreamBuilder::open() const noexcept {
    if (!builder_) return std::unexpected(failure(Code::invalid_state(), "open stream"));
    AAudioStream* native = nullptr;
    const auto status = AAudioStreamBuilder_openStream(builder_, &native);
    if (status != AAUDIO_OK) return std::unexpected(native_failure(status, "open stream"));
    if (!native) return std::unexpected(failure(Code::platform_error(), "open stream"));
    auto stream = owned<AudioStream>::adopt(AudioStream{native});
    // Only PCM streams are supported by this interface. Reject unsupported
    // actual formats/modes before transferring the ownership obligation.
    auto actual = stream->properties();
    if (!actual) return std::unexpected(actual.error());
    return stream;
}

std::expected<void, AudioStream::Error> AudioStream::close() noexcept {
    if (!stream_) return {};
    const auto status = AAudioStream_close(stream_);
    if (status != AAUDIO_OK) return std::unexpected(native_failure(status, "close stream"));
    stream_ = nullptr;
    return {};
}

void AudioStream::release() noexcept {
    if (!close()) std::terminate();
}

std::expected<void, AudioStream::Error> AudioStream::request_start() const noexcept {
    if (!stream_) return std::unexpected(failure(Code::invalid_state(), "request start"));
    return checked_status(AAudioStream_requestStart(stream_), "request start");
}
std::expected<void, AudioStream::Error> AudioStream::request_pause() const noexcept {
    if (!stream_) return std::unexpected(failure(Code::invalid_state(), "request pause"));
    return checked_status(AAudioStream_requestPause(stream_), "request pause");
}
std::expected<void, AudioStream::Error> AudioStream::request_flush() const noexcept {
    if (!stream_) return std::unexpected(failure(Code::invalid_state(), "request flush"));
    return checked_status(AAudioStream_requestFlush(stream_), "request flush");
}
std::expected<void, AudioStream::Error> AudioStream::request_stop() const noexcept {
    if (!stream_) return std::unexpected(failure(Code::invalid_state(), "request stop"));
    return checked_status(AAudioStream_requestStop(stream_), "request stop");
}

std::expected<std::int32_t, AudioStream::Error> AudioStream::read(
        std::span<std::byte> buffer, std::int32_t frames, std::chrono::nanoseconds timeout) const noexcept {
    auto valid_buffer = validate_transfer(stream_, buffer.data(), buffer.size(), frames, timeout,
                                          AAUDIO_DIRECTION_INPUT, "read stream");
    if (!valid_buffer) return std::unexpected(valid_buffer.error());
    if (frames == 0) return 0;
    return transfer_result(AAudioStream_read(stream_, buffer.data(), frames, timeout.count()), frames, "read stream");
}

std::expected<std::int32_t, AudioStream::Error> AudioStream::write(
        std::span<const std::byte> buffer, std::int32_t frames, std::chrono::nanoseconds timeout) const noexcept {
    auto valid_buffer = validate_transfer(stream_, buffer.data(), buffer.size(), frames, timeout,
                                          AAUDIO_DIRECTION_OUTPUT, "write stream");
    if (!valid_buffer) return std::unexpected(valid_buffer.error());
    if (frames == 0) return 0;
    return transfer_result(AAudioStream_write(stream_, buffer.data(), frames, timeout.count()), frames, "write stream");
}

std::expected<AudioStream::State, AudioStream::Error> AudioStream::state() const noexcept {
    if (!stream_) return std::unexpected(failure(Code::invalid_state(), "query state"));
    const auto current = decode(AAudioStream_getState(stream_), states);
    if (!current) return std::unexpected(failure(Code::not_supported(), "query state"));
    return *current;
}

std::expected<AudioStream::State, AudioStream::Error> AudioStream::wait_for_state_change(
        State input, std::chrono::nanoseconds timeout) const noexcept {
    if (!stream_) return std::unexpected(failure(Code::invalid_state(), "wait for state change"));
    if (timeout.count() < 0) return std::unexpected(failure(Code::invalid_argument(), "wait for state change"));
    aaudio_stream_state_t next = AAUDIO_STREAM_STATE_UNKNOWN;
    const auto status = AAudioStream_waitForStateChange(stream_, encode(input, states), &next, timeout.count());
    if (status != AAUDIO_OK) return std::unexpected(native_failure(status, "wait for state change"));
    const auto result = decode(next, states);
    if (!result) return std::unexpected(failure(Code::not_supported(), "wait for state change"));
    return *result;
}

std::expected<AudioStream::Timestamp, AudioStream::Error> AudioStream::timestamp(Clock clock) const noexcept {
    if (!stream_) return std::unexpected(failure(Code::invalid_state(), "query timestamp"));
    Timestamp result{};
    const auto status = AAudioStream_getTimestamp(stream_, static_cast<clockid_t>(encode(clock, clocks)),
                                                  &result.frame_position, &result.time_nanoseconds);
    if (status != AAUDIO_OK) return std::unexpected(native_failure(status, "query timestamp"));
    return result;
}

std::expected<AudioStream::Properties, AudioStream::Error> AudioStream::properties() const noexcept {
    if (!stream_) return std::unexpected(failure(Code::invalid_state(), "query properties"));
    const auto direction = decode(AAudioStream_getDirection(stream_), directions);
    const auto format = decode(AAudioStream_getFormat(stream_), formats);
    const auto sharing = decode(AAudioStream_getSharingMode(stream_), sharing_modes);
    const auto performance = decode(AAudioStream_getPerformanceMode(stream_), performance_modes);
    if (!direction || !format || !sharing || !performance)
        return std::unexpected(failure(Code::not_supported(), "query properties"));
    const auto rate = AAudioStream_getSampleRate(stream_);
    const auto channels = AAudioStream_getChannelCount(stream_);
    if (rate <= 0 || channels <= 0)
        return std::unexpected(failure(Code::platform_error(), "query properties"));
    return Properties{*direction, *format, *sharing, *performance, rate, channels,
        AAudioStream_getDeviceId(stream_), AAudioStream_getFramesPerBurst(stream_),
        AAudioStream_getBufferCapacityInFrames(stream_), AAudioStream_getBufferSizeInFrames(stream_),
        AAudioStream_getXRunCount(stream_), AAudioStream_getFramesRead(stream_),
        AAudioStream_getFramesWritten(stream_)};
}

std::expected<std::int32_t, AudioStream::Error> AudioStream::set_buffer_size_frames(std::int32_t frames) const noexcept {
    if (!stream_) return std::unexpected(failure(Code::invalid_state(), "set buffer size"));
    if (frames <= 0) return std::unexpected(failure(Code::invalid_argument(), "set buffer size"));
    const auto result = AAudioStream_setBufferSizeInFrames(stream_, frames);
    if (result < 0) return std::unexpected(native_failure(result, "set buffer size"));
    return result;
}

} // namespace jl::backend::ndk
