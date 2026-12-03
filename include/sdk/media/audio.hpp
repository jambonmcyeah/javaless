#pragma once

#include <backend/contracts/media/audio.hpp>
#include <backend/selected.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

namespace sdk::media {

// The selected backend owns the categorical values and statuses used directly
// by this frontend. Audio owns configuration, validation and convenience policy.
template<backend::contracts::media::Audio::Provider T = backend::DefaultBackend>
class Audio final {
    using Native = typename T::Audio;

public:
    // The status is the backend's exact value, including unknown native failures.
    // Operation names and diagnostic text are static literals; errors never allocate.
    struct Error final {
        typename Native::Status code;
        std::string_view operation;
        [[nodiscard, clang::always_inline]] constexpr std::string_view message() const noexcept {
            if (code == Native::Status::illegal_argument() || code == Native::Status::null_value() ||
                code == Native::Status::out_of_range()) return "invalid audio argument";
            if (code == Native::Status::invalid_state() || code == Native::Status::invalid_handle())
                return "invalid audio state";
            if (code == Native::Status::invalid_format()) return "unsupported audio sample format";
            if (code == Native::Status::invalid_rate()) return "unsupported audio sample rate";
            if (code == Native::Status::unimplemented()) return "audio operation is unsupported";
            if (code == Native::Status::disconnected()) return "audio device disconnected";
            if (code == Native::Status::timeout()) return "audio operation timed out";
            if (code == Native::Status::unavailable() || code == Native::Status::no_free_handles() ||
                code == Native::Status::no_memory() || code == Native::Status::would_block() ||
                code == Native::Status::no_service()) return "audio resource is unavailable";
            return "native audio operation failed";
        }
    };

    struct Configuration final {
        typename Native::Direction direction = Native::Direction::playback();
        std::optional<typename Native::Format> format;
        typename Native::SharingMode sharing_mode = Native::SharingMode::shared();
        typename Native::PerformanceMode performance_mode = Native::PerformanceMode::none();
        typename Native::Usage usage = Native::Usage::media();
        typename Native::ContentType content_type = Native::ContentType::music();
        typename Native::InputPreset input_preset = Native::InputPreset::generic();
        // nullopt chooses the platform default. Explicit requests must be positive.
        std::optional<std::int32_t> sample_rate_hz;
        std::optional<std::int32_t> channel_count;
        std::optional<std::int32_t> device_id;
        std::optional<std::int32_t> buffer_capacity_frames;
    };

    struct Properties final {
        typename Native::Direction direction;
        typename Native::Format format;
        typename Native::SharingMode sharing_mode;
        typename Native::PerformanceMode performance_mode;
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
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "request start"));
            return checked_status(backend_.request_start(), "request start");
        }
        [[nodiscard, clang::always_inline]] std::expected<void, Error> request_pause() const noexcept {
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "request pause"));
            return checked_status(backend_.request_pause(), "request pause");
        }
        [[nodiscard, clang::always_inline]] std::expected<void, Error> request_flush() const noexcept {
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "request flush"));
            return checked_status(backend_.request_flush(), "request flush");
        }
        [[nodiscard, clang::always_inline]] std::expected<void, Error> request_stop() const noexcept {
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "request stop"));
            return checked_status(backend_.request_stop(), "request stop");
        }
        [[nodiscard]] std::expected<std::int32_t, Error> read(std::span<std::byte> buffer,
                std::int32_t frames, std::chrono::nanoseconds timeout) const noexcept {
            auto valid_buffer = validate_transfer(backend_, buffer.data(), buffer.size(), frames,
                                                 timeout, Native::Direction::capture(), "read stream");
            if (!valid_buffer) return std::unexpected(valid_buffer.error());
            if (frames == 0) return 0;
            return transfer_result(backend_.read(buffer.data(), frames, timeout.count()), frames, "read stream");
        }
        [[nodiscard]] std::expected<std::int32_t, Error> write(std::span<const std::byte> buffer,
                std::int32_t frames, std::chrono::nanoseconds timeout) const noexcept {
            auto valid_buffer = validate_transfer(backend_, buffer.data(), buffer.size(), frames,
                                                 timeout, Native::Direction::playback(), "write stream");
            if (!valid_buffer) return std::unexpected(valid_buffer.error());
            if (frames == 0) return 0;
            return transfer_result(backend_.write(buffer.data(), frames, timeout.count()), frames, "write stream");
        }
        // Cached client state. Waiting from unknown with a zero timeout asks
        // the backend to refresh service-driven state without blocking.
        [[nodiscard]] std::expected<typename Native::State, Error> state() const noexcept {
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "query state"));
            return backend_.state();
        }
        [[nodiscard]] std::expected<typename Native::State, Error> wait_for_state_change(typename Native::State input,
                std::chrono::nanoseconds timeout) const noexcept {
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "wait for state change"));
            if (timeout.count() < 0) return std::unexpected(failure(Native::Status::illegal_argument(), "wait for state change"));
            auto next = Native::State::unknown();
            const auto status = backend_.wait_for_state_change(input, next, timeout.count());
            if (status != Native::Status::ok()) return std::unexpected(failure(status, "wait for state change"));
            return next;
        }
        [[nodiscard]] std::expected<Timestamp, Error> timestamp(typename Native::Clock clock) const noexcept {
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "query timestamp"));
            Timestamp result{};
            const auto status = backend_.get_timestamp(clock, result.frame_position, result.time_nanoseconds);
            if (status != Native::Status::ok()) return std::unexpected(failure(status, "query timestamp"));
            return result;
        }
        [[nodiscard]] std::expected<Properties, Error> properties() const noexcept {
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "query properties"));
            const auto rate = backend_.sample_rate();
            const auto channels = backend_.channel_count();
            if (rate <= 0 || channels <= 0)
                return std::unexpected(failure(Native::Status::internal(), "query properties"));
            return Properties{backend_.direction(), backend_.format(), backend_.sharing_mode(),
                backend_.performance_mode(), rate, channels,
                backend_.device_id(), backend_.frames_per_burst(), backend_.buffer_capacity_frames(),
                backend_.buffer_size_frames(), backend_.xrun_count(), backend_.frames_read(), backend_.frames_written()};
        }
        [[nodiscard]] std::expected<std::int32_t, Error> set_buffer_size_frames(std::int32_t frames) const noexcept {
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "set buffer size"));
            if (frames <= 0) return std::unexpected(failure(Native::Status::illegal_argument(), "set buffer size"));
            const auto result = backend_.set_buffer_size_frames(frames);
            if (!result) return std::unexpected(failure(result.error(), "set buffer size"));
            return *result;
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

        [[nodiscard]] static std::expected<core::owned<StreamBuilder>, Error> create() noexcept {
            auto builder = Native::StreamBuilder::create();
            if (!builder) return std::unexpected(failure(builder.error(), "create builder"));
            return core::owned<StreamBuilder>::adopt(StreamBuilder{builder->detach()});
        }
        // Check every value before the first native setter; applying a valid
        // configuration also clears optional values from earlier requests.
        [[nodiscard]] std::expected<void, Error> configure(const Configuration& config) const noexcept {
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "configure builder"));
            if (!positive_or_default(config.sample_rate_hz) || !positive_or_default(config.channel_count) ||
                !positive_or_default(config.device_id) || !positive_or_default(config.buffer_capacity_frames))
                return std::unexpected(failure(Native::Status::illegal_argument(), "configure builder"));
            if (config.format && *config.format != Native::Format::unspecified() && !supported_format(*config.format))
                return std::unexpected(failure(Native::Status::invalid_format(), "configure builder"));
            backend_.set_direction(config.direction);
            backend_.set_format(config.format.value_or(Native::Format::unspecified()));
            backend_.set_sharing_mode(config.sharing_mode);
            backend_.set_performance_mode(config.performance_mode);
            backend_.set_usage(config.usage);
            backend_.set_content_type(config.content_type);
            backend_.set_input_preset(config.input_preset);
            backend_.set_sample_rate(config.sample_rate_hz.value_or(Native::unspecified));
            backend_.set_channel_count(config.channel_count.value_or(Native::unspecified));
            backend_.set_device_id(config.device_id.value_or(Native::unspecified));
            backend_.set_buffer_capacity_frames(config.buffer_capacity_frames.value_or(Native::unspecified));
            return {};
        }
        [[nodiscard]] std::expected<core::owned<Stream>, Error> open() const noexcept {
            if (!valid()) return std::unexpected(failure(Native::Status::invalid_state(), "open stream"));
            auto native = backend_.open();
            if (!native) return std::unexpected(failure(native.error(), "open stream"));
            auto stream = core::owned<Stream>::adopt(Stream{native->detach()});
            // Validate actual numeric properties while the acquired owner is active.
            // Backend category values remain intact, including future native modes.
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
    [[nodiscard, clang::always_inline]] static Error failure(typename Native::Status code,
                                                           std::string_view operation) noexcept {
        return {code, operation};
    }

    [[nodiscard, clang::always_inline]] static std::expected<void, Error> checked_status(
            typename Native::Status status, std::string_view operation) noexcept {
        if (status != Native::Status::ok()) return std::unexpected(failure(status, operation));
        return {};
    }

    [[nodiscard, clang::always_inline]] static bool supported_format(typename Native::Format format) noexcept {
        return format == Native::Format::signed_i16() || format == Native::Format::float32() ||
               format == Native::Format::packed_i24() || format == Native::Format::signed_i32();
    }

    [[nodiscard]] static bool positive_or_default(std::optional<std::int32_t> value) noexcept {
        return !value || *value > 0;
    }

    [[nodiscard]] static std::expected<void, Error> validate_transfer(const typename Native::Stream& stream,
            const void* data, std::size_t size, std::int32_t frames, std::chrono::nanoseconds timeout,
            typename Native::Direction direction, std::string_view operation) noexcept {
        if (!stream.valid()) return std::unexpected(failure(Native::Status::invalid_state(), operation));
        if (frames < 0 || timeout.count() < 0)
            return std::unexpected(failure(Native::Status::illegal_argument(), operation));
        if (stream.direction() != direction)
            return std::unexpected(failure(Native::Status::invalid_state(), operation));
        if (frames == 0) return {};
        const auto channels = stream.channel_count();
        if (channels <= 0) return std::unexpected(failure(Native::Status::internal(), operation));
        const auto format = stream.format();
        std::size_t bytes_per_sample = 0;
        std::size_t alignment = 1;
        if (format == Native::Format::signed_i16()) { bytes_per_sample = 2; alignment = alignof(std::int16_t); }
        else if (format == Native::Format::float32()) { bytes_per_sample = 4; alignment = alignof(float); }
        else if (format == Native::Format::packed_i24()) bytes_per_sample = 3;
        else if (format == Native::Format::signed_i32()) { bytes_per_sample = 4; alignment = alignof(std::int32_t); }
        else return std::unexpected(failure(Native::Status::invalid_format(), operation));
        const auto channel_count = static_cast<std::size_t>(channels);
        if (channel_count > std::numeric_limits<std::size_t>::max() / bytes_per_sample)
            return std::unexpected(failure(Native::Status::illegal_argument(), operation));
        const auto bytes_per_frame = channel_count * bytes_per_sample;
        if (!data || static_cast<std::size_t>(frames) > size / bytes_per_frame ||
            reinterpret_cast<std::uintptr_t>(data) % alignment != 0)
            return std::unexpected(failure(Native::Status::illegal_argument(), operation));
        return {};
    }

    [[nodiscard]] static std::expected<std::int32_t, Error> transfer_result(std::expected<std::int32_t, typename Native::Status> result,
            std::int32_t requested, std::string_view operation) noexcept {
        if (!result) return std::unexpected(failure(result.error(), operation));
        if (*result > requested) return std::unexpected(failure(Native::Status::internal(), operation));
        return *result;
    }
};

} // namespace sdk::media
