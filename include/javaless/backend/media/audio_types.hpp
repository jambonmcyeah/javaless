#pragma once

#include <javaless/core/build.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>

namespace jl::backend::media {

// Closed values have no numeric ABI. Only the NDK adapter maps these named
// meanings to native constants; other backends may export their own value types.
class [[clang::trivial_abi]] AudioErrorCode final {
public:
    [[nodiscard, clang::always_inline]] static constexpr AudioErrorCode invalid_argument() noexcept {
        return AudioErrorCode(Value::invalid_argument);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioErrorCode invalid_state() noexcept {
        return AudioErrorCode(Value::invalid_state);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioErrorCode not_supported() noexcept {
        return AudioErrorCode(Value::not_supported);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioErrorCode permission_denied() noexcept {
        return AudioErrorCode(Value::permission_denied);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioErrorCode platform_error() noexcept {
        return AudioErrorCode(Value::platform_error);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioErrorCode disconnected() noexcept {
        return AudioErrorCode(Value::disconnected);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioErrorCode timed_out() noexcept {
        return AudioErrorCode(Value::timed_out);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioErrorCode unavailable() noexcept {
        return AudioErrorCode(Value::unavailable);
    }
    friend constexpr bool operator==(AudioErrorCode, AudioErrorCode) noexcept = default;

private:
    enum class Value : std::uint8_t { invalid_argument, invalid_state, not_supported, permission_denied, platform_error, disconnected, timed_out, unavailable };
    explicit constexpr AudioErrorCode(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] AudioDirection final {
public:
    [[nodiscard, clang::always_inline]] static constexpr AudioDirection playback() noexcept {
        return AudioDirection(Value::playback);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioDirection capture() noexcept {
        return AudioDirection(Value::capture);
    }
    friend constexpr bool operator==(AudioDirection, AudioDirection) noexcept = default;

private:
    enum class Value : std::uint8_t { playback, capture };
    explicit constexpr AudioDirection(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] AudioSampleFormat final {
public:
    [[nodiscard, clang::always_inline]] static constexpr AudioSampleFormat signed_i16() noexcept {
        return AudioSampleFormat(Value::signed_i16);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioSampleFormat float32() noexcept {
        return AudioSampleFormat(Value::float32);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioSampleFormat packed_i24() noexcept {
        return AudioSampleFormat(Value::packed_i24);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioSampleFormat signed_i32() noexcept {
        return AudioSampleFormat(Value::signed_i32);
    }
    friend constexpr bool operator==(AudioSampleFormat, AudioSampleFormat) noexcept = default;

private:
    enum class Value : std::uint8_t { signed_i16, float32, packed_i24, signed_i32 };
    explicit constexpr AudioSampleFormat(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] AudioSharingMode final {
public:
    [[nodiscard, clang::always_inline]] static constexpr AudioSharingMode shared() noexcept {
        return AudioSharingMode(Value::shared);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioSharingMode exclusive() noexcept {
        return AudioSharingMode(Value::exclusive);
    }
    friend constexpr bool operator==(AudioSharingMode, AudioSharingMode) noexcept = default;

private:
    enum class Value : std::uint8_t { shared, exclusive };
    explicit constexpr AudioSharingMode(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] AudioPerformanceMode final {
public:
    [[nodiscard, clang::always_inline]] static constexpr AudioPerformanceMode none() noexcept {
        return AudioPerformanceMode(Value::none);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioPerformanceMode power_saving() noexcept {
        return AudioPerformanceMode(Value::power_saving);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioPerformanceMode low_latency() noexcept {
        return AudioPerformanceMode(Value::low_latency);
    }
    friend constexpr bool operator==(AudioPerformanceMode, AudioPerformanceMode) noexcept = default;

private:
    enum class Value : std::uint8_t { none, power_saving, low_latency };
    explicit constexpr AudioPerformanceMode(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] AudioUsage final {
public:
    [[nodiscard, clang::always_inline]] static constexpr AudioUsage media() noexcept {
        return AudioUsage(Value::media);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioUsage game() noexcept {
        return AudioUsage(Value::game);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioUsage voice_communication() noexcept {
        return AudioUsage(Value::voice_communication);
    }
    friend constexpr bool operator==(AudioUsage, AudioUsage) noexcept = default;

private:
    enum class Value : std::uint8_t { media, game, voice_communication };
    explicit constexpr AudioUsage(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] AudioContentType final {
public:
    [[nodiscard, clang::always_inline]] static constexpr AudioContentType speech() noexcept {
        return AudioContentType(Value::speech);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioContentType music() noexcept {
        return AudioContentType(Value::music);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioContentType movie() noexcept {
        return AudioContentType(Value::movie);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioContentType sonification() noexcept {
        return AudioContentType(Value::sonification);
    }
    friend constexpr bool operator==(AudioContentType, AudioContentType) noexcept = default;

private:
    enum class Value : std::uint8_t { speech, music, movie, sonification };
    explicit constexpr AudioContentType(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] AudioInputPreset final {
public:
    [[nodiscard, clang::always_inline]] static constexpr AudioInputPreset generic() noexcept {
        return AudioInputPreset(Value::generic);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioInputPreset camcorder() noexcept {
        return AudioInputPreset(Value::camcorder);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioInputPreset voice_recognition() noexcept {
        return AudioInputPreset(Value::voice_recognition);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioInputPreset voice_communication() noexcept {
        return AudioInputPreset(Value::voice_communication);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioInputPreset unprocessed() noexcept {
        return AudioInputPreset(Value::unprocessed);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioInputPreset voice_performance() noexcept {
        return AudioInputPreset(Value::voice_performance);
    }
    friend constexpr bool operator==(AudioInputPreset, AudioInputPreset) noexcept = default;

private:
    enum class Value : std::uint8_t { generic, camcorder, voice_recognition, voice_communication, unprocessed, voice_performance };
    explicit constexpr AudioInputPreset(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] AudioState final {
public:
    [[nodiscard, clang::always_inline]] static constexpr AudioState uninitialized() noexcept {
        return AudioState(Value::uninitialized);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState unknown() noexcept {
        return AudioState(Value::unknown);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState open() noexcept {
        return AudioState(Value::open);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState starting() noexcept {
        return AudioState(Value::starting);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState started() noexcept {
        return AudioState(Value::started);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState pausing() noexcept {
        return AudioState(Value::pausing);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState paused() noexcept {
        return AudioState(Value::paused);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState flushing() noexcept {
        return AudioState(Value::flushing);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState flushed() noexcept {
        return AudioState(Value::flushed);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState stopping() noexcept {
        return AudioState(Value::stopping);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState stopped() noexcept {
        return AudioState(Value::stopped);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState closing() noexcept {
        return AudioState(Value::closing);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState closed() noexcept {
        return AudioState(Value::closed);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioState disconnected() noexcept {
        return AudioState(Value::disconnected);
    }
    friend constexpr bool operator==(AudioState, AudioState) noexcept = default;

private:
    enum class Value : std::uint8_t { uninitialized, unknown, open, starting, started, pausing, paused, flushing, flushed, stopping, stopped, closing, closed, disconnected };
    explicit constexpr AudioState(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] AudioClock final {
public:
    [[nodiscard, clang::always_inline]] static constexpr AudioClock monotonic() noexcept {
        return AudioClock(Value::monotonic);
    }
    [[nodiscard, clang::always_inline]] static constexpr AudioClock boottime() noexcept {
        return AudioClock(Value::boottime);
    }
    friend constexpr bool operator==(AudioClock, AudioClock) noexcept = default;

private:
    enum class Value : std::uint8_t { monotonic, boottime };
    explicit constexpr AudioClock(Value value) noexcept : value_(value) {}
    Value value_;
};

// All diagnostic text is a static literal. Expected I/O failures never allocate.
struct AudioError final {
    using Code = AudioErrorCode;
    Code code;
    std::int32_t native_code = 0;
    std::string_view operation;
    [[nodiscard, clang::always_inline]] constexpr std::string_view message() const noexcept {
        if (code == Code::invalid_argument()) return "invalid audio argument";
        if (code == Code::invalid_state()) return "invalid audio state";
        if (code == Code::not_supported()) return "audio operation or format is unsupported";
        if (code == Code::permission_denied()) return "audio permission denied";
        if (code == Code::disconnected()) return "audio device disconnected";
        if (code == Code::timed_out()) return "audio operation timed out";
        if (code == Code::unavailable()) return "audio resource is unavailable";
        return "native audio operation failed";
    }
};

struct AudioConfiguration final {
    using Direction = AudioDirection;
    using Format = AudioSampleFormat;
    using SharingMode = AudioSharingMode;
    using PerformanceMode = AudioPerformanceMode;
    using Usage = AudioUsage;
    using ContentType = AudioContentType;
    using InputPreset = AudioInputPreset;

    Direction direction = Direction::playback();
    std::optional<Format> format;
    SharingMode sharing_mode = SharingMode::shared();
    PerformanceMode performance_mode = PerformanceMode::none();
    Usage usage = Usage::media();
    ContentType content_type = ContentType::music();
    InputPreset input_preset = InputPreset::generic();
    // nullopt chooses the platform default. Explicit requests must be positive.
    std::optional<std::int32_t> sample_rate_hz;
    std::optional<std::int32_t> channel_count;
    std::optional<std::int32_t> device_id;
    std::optional<std::int32_t> buffer_capacity_frames;
};

struct AudioProperties final {
    using Direction = AudioDirection;
    using Format = AudioSampleFormat;
    using SharingMode = AudioSharingMode;
    using PerformanceMode = AudioPerformanceMode;

    Direction direction;
    Format format;
    SharingMode sharing_mode;
    PerformanceMode performance_mode;
    std::int32_t sample_rate_hz;
    std::int32_t channel_count;
    std::int32_t device_id;
    std::int32_t frames_per_burst;
    std::int32_t buffer_capacity_frames;
    std::int32_t buffer_size_frames;
    std::int32_t xrun_count;
    std::int64_t frames_read;
    std::int64_t frames_written;
};

struct AudioTimestamp final {
    std::int64_t frame_position;
    std::int64_t time_nanoseconds;
};

} // namespace jl::backend::media
