#pragma once

#include <javaless/backend/media/audio.hpp>
#include <javaless/backend/selected.hpp>
#include <javaless/backend/value_types.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace jl::media {

// Audio owns the public vocabulary, configuration and convenience policy.
// The selected backend supplies only native-shaped operations and constants.
template<backend::media::AudioProvider T = DefaultBackend>
class Audio final {
    using Native = typename T::Audio;

public:
    // Public values have one defining scope and no numeric ABI. The frontend
    // maps their meanings through the selected backend's named native constants.
    class [[clang::trivial_abi]] ErrorCode final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr ErrorCode invalid_argument() noexcept {
            return ErrorCode(Value::invalid_argument);
        }
        [[nodiscard, clang::always_inline]] static constexpr ErrorCode invalid_state() noexcept {
            return ErrorCode(Value::invalid_state);
        }
        [[nodiscard, clang::always_inline]] static constexpr ErrorCode not_supported() noexcept {
            return ErrorCode(Value::not_supported);
        }
        [[nodiscard, clang::always_inline]] static constexpr ErrorCode permission_denied() noexcept {
            return ErrorCode(Value::permission_denied);
        }
        [[nodiscard, clang::always_inline]] static constexpr ErrorCode platform_error() noexcept {
            return ErrorCode(Value::platform_error);
        }
        [[nodiscard, clang::always_inline]] static constexpr ErrorCode disconnected() noexcept {
            return ErrorCode(Value::disconnected);
        }
        [[nodiscard, clang::always_inline]] static constexpr ErrorCode timed_out() noexcept {
            return ErrorCode(Value::timed_out);
        }
        [[nodiscard, clang::always_inline]] static constexpr ErrorCode unavailable() noexcept {
            return ErrorCode(Value::unavailable);
        }
        friend constexpr bool operator==(ErrorCode, ErrorCode) noexcept = default;

    private:
        enum class Value : std::uint8_t { invalid_argument, invalid_state, not_supported, permission_denied, platform_error, disconnected, timed_out, unavailable };
        explicit constexpr ErrorCode(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class [[clang::trivial_abi]] Direction final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Direction playback() noexcept {
            return Direction(Value::playback);
        }
        [[nodiscard, clang::always_inline]] static constexpr Direction capture() noexcept {
            return Direction(Value::capture);
        }
        friend constexpr bool operator==(Direction, Direction) noexcept = default;

    private:
        enum class Value : std::uint8_t { playback, capture };
        explicit constexpr Direction(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class [[clang::trivial_abi]] Format final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Format signed_i16() noexcept {
            return Format(Value::signed_i16);
        }
        [[nodiscard, clang::always_inline]] static constexpr Format float32() noexcept {
            return Format(Value::float32);
        }
        [[nodiscard, clang::always_inline]] static constexpr Format packed_i24() noexcept {
            return Format(Value::packed_i24);
        }
        [[nodiscard, clang::always_inline]] static constexpr Format signed_i32() noexcept {
            return Format(Value::signed_i32);
        }
        friend constexpr bool operator==(Format, Format) noexcept = default;

    private:
        enum class Value : std::uint8_t { signed_i16, float32, packed_i24, signed_i32 };
        explicit constexpr Format(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class [[clang::trivial_abi]] SharingMode final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr SharingMode shared() noexcept {
            return SharingMode(Value::shared);
        }
        [[nodiscard, clang::always_inline]] static constexpr SharingMode exclusive() noexcept {
            return SharingMode(Value::exclusive);
        }
        friend constexpr bool operator==(SharingMode, SharingMode) noexcept = default;

    private:
        enum class Value : std::uint8_t { shared, exclusive };
        explicit constexpr SharingMode(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class [[clang::trivial_abi]] PerformanceMode final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr PerformanceMode none() noexcept {
            return PerformanceMode(Value::none);
        }
        [[nodiscard, clang::always_inline]] static constexpr PerformanceMode power_saving() noexcept {
            return PerformanceMode(Value::power_saving);
        }
        [[nodiscard, clang::always_inline]] static constexpr PerformanceMode low_latency() noexcept {
            return PerformanceMode(Value::low_latency);
        }
        friend constexpr bool operator==(PerformanceMode, PerformanceMode) noexcept = default;

    private:
        enum class Value : std::uint8_t { none, power_saving, low_latency };
        explicit constexpr PerformanceMode(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class [[clang::trivial_abi]] Usage final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Usage media() noexcept {
            return Usage(Value::media);
        }
        [[nodiscard, clang::always_inline]] static constexpr Usage game() noexcept {
            return Usage(Value::game);
        }
        [[nodiscard, clang::always_inline]] static constexpr Usage voice_communication() noexcept {
            return Usage(Value::voice_communication);
        }
        friend constexpr bool operator==(Usage, Usage) noexcept = default;

    private:
        enum class Value : std::uint8_t { media, game, voice_communication };
        explicit constexpr Usage(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class [[clang::trivial_abi]] ContentType final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr ContentType speech() noexcept {
            return ContentType(Value::speech);
        }
        [[nodiscard, clang::always_inline]] static constexpr ContentType music() noexcept {
            return ContentType(Value::music);
        }
        [[nodiscard, clang::always_inline]] static constexpr ContentType movie() noexcept {
            return ContentType(Value::movie);
        }
        [[nodiscard, clang::always_inline]] static constexpr ContentType sonification() noexcept {
            return ContentType(Value::sonification);
        }
        friend constexpr bool operator==(ContentType, ContentType) noexcept = default;

    private:
        enum class Value : std::uint8_t { speech, music, movie, sonification };
        explicit constexpr ContentType(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class [[clang::trivial_abi]] InputPreset final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr InputPreset generic() noexcept {
            return InputPreset(Value::generic);
        }
        [[nodiscard, clang::always_inline]] static constexpr InputPreset camcorder() noexcept {
            return InputPreset(Value::camcorder);
        }
        [[nodiscard, clang::always_inline]] static constexpr InputPreset voice_recognition() noexcept {
            return InputPreset(Value::voice_recognition);
        }
        [[nodiscard, clang::always_inline]] static constexpr InputPreset voice_communication() noexcept {
            return InputPreset(Value::voice_communication);
        }
        [[nodiscard, clang::always_inline]] static constexpr InputPreset unprocessed() noexcept {
            return InputPreset(Value::unprocessed);
        }
        [[nodiscard, clang::always_inline]] static constexpr InputPreset voice_performance() noexcept {
            return InputPreset(Value::voice_performance);
        }
        friend constexpr bool operator==(InputPreset, InputPreset) noexcept = default;

    private:
        enum class Value : std::uint8_t { generic, camcorder, voice_recognition, voice_communication, unprocessed, voice_performance };
        explicit constexpr InputPreset(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class [[clang::trivial_abi]] State final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr State uninitialized() noexcept {
            return State(Value::uninitialized);
        }
        [[nodiscard, clang::always_inline]] static constexpr State unknown() noexcept {
            return State(Value::unknown);
        }
        [[nodiscard, clang::always_inline]] static constexpr State open() noexcept {
            return State(Value::open);
        }
        [[nodiscard, clang::always_inline]] static constexpr State starting() noexcept {
            return State(Value::starting);
        }
        [[nodiscard, clang::always_inline]] static constexpr State started() noexcept {
            return State(Value::started);
        }
        [[nodiscard, clang::always_inline]] static constexpr State pausing() noexcept {
            return State(Value::pausing);
        }
        [[nodiscard, clang::always_inline]] static constexpr State paused() noexcept {
            return State(Value::paused);
        }
        [[nodiscard, clang::always_inline]] static constexpr State flushing() noexcept {
            return State(Value::flushing);
        }
        [[nodiscard, clang::always_inline]] static constexpr State flushed() noexcept {
            return State(Value::flushed);
        }
        [[nodiscard, clang::always_inline]] static constexpr State stopping() noexcept {
            return State(Value::stopping);
        }
        [[nodiscard, clang::always_inline]] static constexpr State stopped() noexcept {
            return State(Value::stopped);
        }
        [[nodiscard, clang::always_inline]] static constexpr State closing() noexcept {
            return State(Value::closing);
        }
        [[nodiscard, clang::always_inline]] static constexpr State closed() noexcept {
            return State(Value::closed);
        }
        [[nodiscard, clang::always_inline]] static constexpr State disconnected() noexcept {
            return State(Value::disconnected);
        }
        friend constexpr bool operator==(State, State) noexcept = default;

    private:
        enum class Value : std::uint8_t { uninitialized, unknown, open, starting, started, pausing, paused, flushing, flushed, stopping, stopped, closing, closed, disconnected };
        explicit constexpr State(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class [[clang::trivial_abi]] Clock final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Clock monotonic() noexcept {
            return Clock(Value::monotonic);
        }
        [[nodiscard, clang::always_inline]] static constexpr Clock boottime() noexcept {
            return Clock(Value::boottime);
        }
        friend constexpr bool operator==(Clock, Clock) noexcept = default;

    private:
        enum class Value : std::uint8_t { monotonic, boottime };
        explicit constexpr Clock(Value value) noexcept : value_(value) {}
        Value value_;
    };

    // All diagnostic text is a static literal. Expected I/O failures never allocate.
    struct Error final {
        ErrorCode code;
        std::int32_t native_code = 0;
        std::string_view operation;
        [[nodiscard, clang::always_inline]] constexpr std::string_view message() const noexcept {
            if (code == ErrorCode::invalid_argument()) return "invalid audio argument";
            if (code == ErrorCode::invalid_state()) return "invalid audio state";
            if (code == ErrorCode::not_supported()) return "audio operation or format is unsupported";
            if (code == ErrorCode::permission_denied()) return "audio permission denied";
            if (code == ErrorCode::disconnected()) return "audio device disconnected";
            if (code == ErrorCode::timed_out()) return "audio operation timed out";
            if (code == ErrorCode::unavailable()) return "audio resource is unavailable";
            return "native audio operation failed";
        }
    };

    struct Configuration final {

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

    struct Properties final {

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

    struct Timestamp final {
        std::int64_t frame_position;
        std::int64_t time_nanoseconds;
    };

    class StreamBuilder;

    // Views copy identity only. The associated owner must outlive every copy;
    // callers serialize all stream use against close/release.
    class [[clang::trivial_abi]] Stream final {
    public:
        Stream() noexcept = default;
        [[nodiscard, clang::always_inline]] bool valid() const noexcept { return backend_.valid(); }
        [[clang::always_inline]] inline void release() noexcept { backend_.release(); }

        // Call on a detached owner. Failure retains this view for retry;
        // success invalidates every alias of the native stream.
        [[nodiscard, clang::always_inline]] std::expected<void, Error> close() noexcept {
            return checked_status(backend_.close(), "close stream");
        }
        [[nodiscard, clang::always_inline]] std::expected<void, Error> request_start() const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "request start"));
            return checked_status(backend_.request_start(), "request start");
        }
        [[nodiscard, clang::always_inline]] std::expected<void, Error> request_pause() const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "request pause"));
            return checked_status(backend_.request_pause(), "request pause");
        }
        [[nodiscard, clang::always_inline]] std::expected<void, Error> request_flush() const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "request flush"));
            return checked_status(backend_.request_flush(), "request flush");
        }
        [[nodiscard, clang::always_inline]] std::expected<void, Error> request_stop() const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "request stop"));
            return checked_status(backend_.request_stop(), "request stop");
        }
        [[nodiscard]] std::expected<std::int32_t, Error> read(std::span<std::byte> buffer,
                std::int32_t frames, std::chrono::nanoseconds timeout) const noexcept {
            auto valid_buffer = validate_transfer(backend_, buffer.data(), buffer.size(), frames,
                                                 timeout, Native::direction_capture, "read stream");
            if (!valid_buffer) return std::unexpected(valid_buffer.error());
            if (frames == 0) return 0;
            return transfer_result(backend_.read(buffer.data(), frames, timeout.count()), frames, "read stream");
        }
        [[nodiscard]] std::expected<std::int32_t, Error> write(std::span<const std::byte> buffer,
                std::int32_t frames, std::chrono::nanoseconds timeout) const noexcept {
            auto valid_buffer = validate_transfer(backend_, buffer.data(), buffer.size(), frames,
                                                 timeout, Native::direction_playback, "write stream");
            if (!valid_buffer) return std::unexpected(valid_buffer.error());
            if (frames == 0) return 0;
            return transfer_result(backend_.write(buffer.data(), frames, timeout.count()), frames, "write stream");
        }
        // Cached client state. Waiting from unknown with a zero timeout asks
        // the backend to refresh service-driven state without blocking.
        [[nodiscard]] std::expected<State, Error> state() const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "query state"));
            const auto current = decode(backend_.state(), states());
            if (!current) return std::unexpected(failure(ErrorCode::not_supported(), "query state"));
            return *current;
        }
        [[nodiscard]] std::expected<State, Error> wait_for_state_change(State input,
                std::chrono::nanoseconds timeout) const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "wait for state change"));
            if (timeout.count() < 0) return std::unexpected(failure(ErrorCode::invalid_argument(), "wait for state change"));
            auto next = Native::state_unknown;
            const auto status = backend_.wait_for_state_change(encode(input, states()), next, timeout.count());
            if (status != Native::ok) return std::unexpected(native_failure(status, "wait for state change"));
            const auto result = decode(next, states());
            if (!result) return std::unexpected(failure(ErrorCode::not_supported(), "wait for state change"));
            return *result;
        }
        [[nodiscard]] std::expected<Timestamp, Error> timestamp(Clock clock) const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "query timestamp"));
            Timestamp result{};
            const auto status = backend_.get_timestamp(encode(clock, clocks()), result.frame_position, result.time_nanoseconds);
            if (status != Native::ok) return std::unexpected(native_failure(status, "query timestamp"));
            return result;
        }
        [[nodiscard]] std::expected<Properties, Error> properties() const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "query properties"));
            const auto direction = decode(backend_.direction(), directions());
            const auto format = decode(backend_.format(), formats());
            const auto sharing = decode(backend_.sharing_mode(), sharing_modes());
            const auto performance = decode(backend_.performance_mode(), performance_modes());
            if (!direction || !format || !sharing || !performance)
                return std::unexpected(failure(ErrorCode::not_supported(), "query properties"));
            const auto rate = backend_.sample_rate();
            const auto channels = backend_.channel_count();
            if (rate <= 0 || channels <= 0)
                return std::unexpected(failure(ErrorCode::platform_error(), "query properties"));
            return Properties{*direction, *format, *sharing, *performance, rate, channels,
                backend_.device_id(), backend_.frames_per_burst(), backend_.buffer_capacity_frames(),
                backend_.buffer_size_frames(), backend_.xrun_count(), backend_.frames_read(), backend_.frames_written()};
        }
        [[nodiscard]] std::expected<std::int32_t, Error> set_buffer_size_frames(std::int32_t frames) const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "set buffer size"));
            if (frames <= 0) return std::unexpected(failure(ErrorCode::invalid_argument(), "set buffer size"));
            const auto result = backend_.set_buffer_size_frames(frames);
            if (result < 0) return std::unexpected(native_failure(result, "set buffer size"));
            return result;
        }

    private:
        friend class StreamBuilder;
        explicit Stream(typename Native::Stream stream) noexcept : backend_(stream) {
            static_assert(sizeof(Stream) == sizeof(typename Native::Stream));
        }
        typename Native::Stream backend_;
    };

    class [[clang::trivial_abi]] StreamBuilder final {
    public:
        StreamBuilder() noexcept = default;
        [[nodiscard, clang::always_inline]] bool valid() const noexcept { return backend_.valid(); }
        [[clang::always_inline]] inline void release() noexcept { backend_.release(); }

        [[nodiscard]] static std::expected<owned<StreamBuilder>, Error> create() noexcept {
            auto builder = Native::StreamBuilder::create();
            if (!builder) return std::unexpected(native_failure(builder.error(), "create builder"));
            return owned<StreamBuilder>::adopt(StreamBuilder{builder->detach()});
        }
        // Check every value before the first native setter; applying a valid
        // configuration also clears optional values from earlier requests.
        [[nodiscard]] std::expected<void, Error> configure(const Configuration& config) const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "configure builder"));
            if (!positive_or_default(config.sample_rate_hz) || !positive_or_default(config.channel_count) ||
                !positive_or_default(config.device_id) || !positive_or_default(config.buffer_capacity_frames))
                return std::unexpected(failure(ErrorCode::invalid_argument(), "configure builder"));
            backend_.set_direction(encode(config.direction, directions()));
            backend_.set_format(config.format ? encode(*config.format, formats()) : Native::format_unspecified);
            backend_.set_sharing_mode(encode(config.sharing_mode, sharing_modes()));
            backend_.set_performance_mode(encode(config.performance_mode, performance_modes()));
            backend_.set_usage(encode(config.usage, usages()));
            backend_.set_content_type(encode(config.content_type, content_types()));
            backend_.set_input_preset(encode(config.input_preset, input_presets()));
            backend_.set_sample_rate(config.sample_rate_hz.value_or(Native::unspecified));
            backend_.set_channel_count(config.channel_count.value_or(Native::unspecified));
            backend_.set_device_id(config.device_id.value_or(Native::unspecified));
            backend_.set_buffer_capacity_frames(config.buffer_capacity_frames.value_or(Native::unspecified));
            return {};
        }
        [[nodiscard]] std::expected<owned<Stream>, Error> open() const noexcept {
            if (!valid()) return std::unexpected(failure(ErrorCode::invalid_state(), "open stream"));
            auto native = backend_.open();
            if (!native) return std::unexpected(native_failure(native.error(), "open stream"));
            auto stream = owned<Stream>::adopt(Stream{native->detach()});
            // Unsupported actual modes are frontend policy. Ownership remains
            // active until this check succeeds, so rejection closes the stream.
            auto actual = stream->properties();
            if (!actual) return std::unexpected(actual.error());
            return stream;
        }

    private:
        explicit StreamBuilder(typename Native::StreamBuilder builder) noexcept : backend_(builder) {
            static_assert(sizeof(StreamBuilder) == sizeof(typename Native::StreamBuilder));
        }
        typename Native::StreamBuilder backend_;
    };

private:
    [[nodiscard]] static Error failure(ErrorCode code, std::string_view operation,
                                       std::int32_t native_code = 0) noexcept {
        return {code, native_code, operation};
    }

    [[nodiscard]] static Error native_failure(std::int32_t status, std::string_view operation) noexcept {
        auto code = ErrorCode::platform_error();
        if (status == Native::error_disconnected) code = ErrorCode::disconnected();
        else if (status == Native::error_illegal_argument || status == Native::error_null ||
                 status == Native::error_out_of_range) code = ErrorCode::invalid_argument();
        else if (status == Native::error_invalid_state || status == Native::error_invalid_handle)
            code = ErrorCode::invalid_state();
        else if (status == Native::error_unimplemented || status == Native::error_invalid_format ||
                 status == Native::error_invalid_rate) code = ErrorCode::not_supported();
        else if (status == Native::error_timeout) code = ErrorCode::timed_out();
        else if (status == Native::error_unavailable || status == Native::error_no_free_handles ||
                 status == Native::error_no_memory || status == Native::error_would_block ||
                 status == Native::error_no_service) code = ErrorCode::unavailable();
        return failure(code, operation, status);
    }

    [[nodiscard]] static std::expected<void, Error> checked_status(std::int32_t status,
                                                                 std::string_view operation) noexcept {
        if (status != Native::ok) return std::unexpected(native_failure(status, operation));
        return {};
    }

    template<backend::ClosedCode Value, std::size_t N>
    [[nodiscard, clang::always_inline]] static constexpr std::int32_t encode(Value value,
            const std::array<std::pair<Value, std::int32_t>, N>& values) noexcept {
        for (const auto& [candidate, native] : values) if (candidate == value) return native;
        // Every constructible closed value is listed; omission is a defect.
        std::terminate();
    }

    template<backend::ClosedCode Value, std::size_t N>
    [[nodiscard, clang::always_inline]] static constexpr std::optional<Value> decode(std::int32_t native,
            const std::array<std::pair<Value, std::int32_t>, N>& values) noexcept {
        for (const auto& [candidate, number] : values) if (number == native) return candidate;
        return std::nullopt;
    }

    // Read native values on use: runtime-initialized providers are valid too.
    // These helpers remain constexpr so fixed NDK values can be folded without
    // introducing static initialization order or lazy-initialization guards.
    [[nodiscard, clang::always_inline]] static constexpr std::array<std::pair<Direction, std::int32_t>, 2> directions() noexcept {
        return {{
            {Direction::playback(), Native::direction_playback},
            {Direction::capture(), Native::direction_capture},
        }};
    }

    [[nodiscard, clang::always_inline]] static constexpr std::array<std::pair<Format, std::int32_t>, 4> formats() noexcept {
        return {{
            {Format::signed_i16(), Native::format_i16},
            {Format::float32(), Native::format_float},
            {Format::packed_i24(), Native::format_i24},
            {Format::signed_i32(), Native::format_i32},
        }};
    }

    [[nodiscard, clang::always_inline]] static constexpr std::array<std::pair<SharingMode, std::int32_t>, 2> sharing_modes() noexcept {
        return {{
            {SharingMode::shared(), Native::sharing_shared},
            {SharingMode::exclusive(), Native::sharing_exclusive},
        }};
    }

    [[nodiscard, clang::always_inline]] static constexpr std::array<std::pair<PerformanceMode, std::int32_t>, 3> performance_modes() noexcept {
        return {{
            {PerformanceMode::none(), Native::performance_none},
            {PerformanceMode::power_saving(), Native::performance_power_saving},
            {PerformanceMode::low_latency(), Native::performance_low_latency},
        }};
    }

    [[nodiscard, clang::always_inline]] static constexpr std::array<std::pair<Usage, std::int32_t>, 3> usages() noexcept {
        return {{
            {Usage::media(), Native::usage_media},
            {Usage::game(), Native::usage_game},
            {Usage::voice_communication(), Native::usage_voice_communication},
        }};
    }

    [[nodiscard, clang::always_inline]] static constexpr std::array<std::pair<ContentType, std::int32_t>, 4> content_types() noexcept {
        return {{
            {ContentType::speech(), Native::content_speech},
            {ContentType::music(), Native::content_music},
            {ContentType::movie(), Native::content_movie},
            {ContentType::sonification(), Native::content_sonification},
        }};
    }

    [[nodiscard, clang::always_inline]] static constexpr std::array<std::pair<InputPreset, std::int32_t>, 6> input_presets() noexcept {
        return {{
            {InputPreset::generic(), Native::preset_generic},
            {InputPreset::camcorder(), Native::preset_camcorder},
            {InputPreset::voice_recognition(), Native::preset_voice_recognition},
            {InputPreset::voice_communication(), Native::preset_voice_communication},
            {InputPreset::unprocessed(), Native::preset_unprocessed},
            {InputPreset::voice_performance(), Native::preset_voice_performance},
        }};
    }

    [[nodiscard, clang::always_inline]] static constexpr std::array<std::pair<State, std::int32_t>, 14> states() noexcept {
        return {{
            {State::uninitialized(), Native::state_uninitialized},
            {State::unknown(), Native::state_unknown},
            {State::open(), Native::state_open},
            {State::starting(), Native::state_starting},
            {State::started(), Native::state_started},
            {State::pausing(), Native::state_pausing},
            {State::paused(), Native::state_paused},
            {State::flushing(), Native::state_flushing},
            {State::flushed(), Native::state_flushed},
            {State::stopping(), Native::state_stopping},
            {State::stopped(), Native::state_stopped},
            {State::closing(), Native::state_closing},
            {State::closed(), Native::state_closed},
            {State::disconnected(), Native::state_disconnected},
        }};
    }

    [[nodiscard, clang::always_inline]] static constexpr std::array<std::pair<Clock, std::int32_t>, 2> clocks() noexcept {
        return {{
            {Clock::monotonic(), Native::clock_monotonic},
            {Clock::boottime(), Native::clock_boottime},
        }};
    }

    [[nodiscard]] static bool positive_or_default(std::optional<std::int32_t> value) noexcept {
        return !value || *value > 0;
    }

    [[nodiscard]] static std::expected<void, Error> validate_transfer(const typename Native::Stream& stream,
            const void* data, std::size_t size, std::int32_t frames, std::chrono::nanoseconds timeout,
            std::int32_t direction, std::string_view operation) noexcept {
        if (!stream.valid()) return std::unexpected(failure(ErrorCode::invalid_state(), operation));
        if (frames < 0 || timeout.count() < 0)
            return std::unexpected(failure(ErrorCode::invalid_argument(), operation));
        if (stream.direction() != direction)
            return std::unexpected(failure(ErrorCode::invalid_state(), operation));
        if (frames == 0) return {};
        const auto channels = stream.channel_count();
        if (channels <= 0) return std::unexpected(failure(ErrorCode::platform_error(), operation));
        const auto format = stream.format();
        std::size_t bytes_per_sample = 0;
        std::size_t alignment = 1;
        if (format == Native::format_i16) { bytes_per_sample = 2; alignment = alignof(std::int16_t); }
        else if (format == Native::format_float) { bytes_per_sample = 4; alignment = alignof(float); }
        else if (format == Native::format_i24) bytes_per_sample = 3;
        else if (format == Native::format_i32) { bytes_per_sample = 4; alignment = alignof(std::int32_t); }
        else return std::unexpected(failure(ErrorCode::not_supported(), operation));
        const auto channel_count = static_cast<std::size_t>(channels);
        if (channel_count > std::numeric_limits<std::size_t>::max() / bytes_per_sample)
            return std::unexpected(failure(ErrorCode::invalid_argument(), operation));
        const auto bytes_per_frame = channel_count * bytes_per_sample;
        if (!data || static_cast<std::size_t>(frames) > size / bytes_per_frame ||
            reinterpret_cast<std::uintptr_t>(data) % alignment != 0)
            return std::unexpected(failure(ErrorCode::invalid_argument(), operation));
        return {};
    }

    [[nodiscard]] static std::expected<std::int32_t, Error> transfer_result(std::int32_t status,
            std::int32_t requested, std::string_view operation) noexcept {
        if (status < 0) return std::unexpected(native_failure(status, operation));
        if (status > requested) return std::unexpected(failure(ErrorCode::platform_error(), operation, status));
        return status;
    }
};

} // namespace jl::media
