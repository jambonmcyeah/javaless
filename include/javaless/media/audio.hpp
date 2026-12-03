#pragma once

#include <javaless/backend/media/audio.hpp>
#include <javaless/backend/selected.hpp>

#include <utility>

namespace jl::media {

template<backend::media::AudioProvider T = DefaultBackend>
class AudioStreamBuilder;

template<backend::media::AudioProvider T = DefaultBackend>
class AudioStream;

// Codes, configuration, properties and errors belong to the audio module. The
// stream and builder remain ordinary views with explicit owned lifetimes.
template<backend::media::AudioProvider T = DefaultBackend>
class Audio final {
    using Implementation = typename T::Audio;
public:
    using StreamBuilder = AudioStreamBuilder<T>;
    using Stream = AudioStream<T>;
    using Error = typename Implementation::Error;
    using Configuration = typename Implementation::Configuration;
    using Properties = typename Implementation::Properties;
    using Direction = typename Implementation::Direction;
    using Format = typename Implementation::Format;
    using SharingMode = typename Implementation::SharingMode;
    using PerformanceMode = typename Implementation::PerformanceMode;
    using Usage = typename Implementation::Usage;
    using ContentType = typename Implementation::ContentType;
    using InputPreset = typename Implementation::InputPreset;
    using State = typename Implementation::State;
    using Clock = typename Implementation::Clock;
    using Timestamp = typename Implementation::Timestamp;
};

// Non-owning views. Copying never acquires a stream or extends its lifetime.
// Factories transfer one cleanup obligation into owned<View>. Call close on a
// detached owner; successful close invalidates every borrowed copy.
template<backend::media::AudioProvider T>
class [[clang::trivial_abi]] AudioStream final {
    using Implementation = typename T::Audio::Stream;

public:
    using Error = typename Implementation::Error;
    using Properties = typename Implementation::Properties;
    using State = typename Implementation::State;
    using Clock = typename Implementation::Clock;
    using Timestamp = typename Implementation::Timestamp;

    AudioStream() noexcept = default;
    [[clang::always_inline]] inline void release() noexcept { backend_.release(); }
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return backend_.valid(); }
    [[nodiscard, clang::always_inline]] std::expected<void, Error> close() noexcept { return backend_.close(); }
    [[nodiscard, clang::always_inline]] std::expected<void, Error> request_start() const noexcept { return backend_.request_start(); }
    [[nodiscard, clang::always_inline]] std::expected<void, Error> request_pause() const noexcept { return backend_.request_pause(); }
    [[nodiscard, clang::always_inline]] std::expected<void, Error> request_flush() const noexcept { return backend_.request_flush(); }
    [[nodiscard, clang::always_inline]] std::expected<void, Error> request_stop() const noexcept { return backend_.request_stop(); }
    [[nodiscard, clang::always_inline]] std::expected<std::int32_t, Error> read(
        std::span<std::byte> buffer, std::int32_t frames, std::chrono::nanoseconds timeout) const noexcept {
        return backend_.read(buffer, frames, timeout);
    }
    [[nodiscard, clang::always_inline]] std::expected<std::int32_t, Error> write(
        std::span<const std::byte> buffer, std::int32_t frames, std::chrono::nanoseconds timeout) const noexcept {
        return backend_.write(buffer, frames, timeout);
    }
    [[nodiscard, clang::always_inline]] std::expected<State, Error> state() const noexcept { return backend_.state(); }
    [[nodiscard, clang::always_inline]] std::expected<State, Error> wait_for_state_change(
        State input, std::chrono::nanoseconds timeout) const noexcept {
        return backend_.wait_for_state_change(input, timeout);
    }
    [[nodiscard, clang::always_inline]] std::expected<Timestamp, Error> timestamp(Clock clock) const noexcept {
        return backend_.timestamp(clock);
    }
    [[nodiscard, clang::always_inline]] std::expected<Properties, Error> properties() const noexcept {
        return backend_.properties();
    }
    [[nodiscard, clang::always_inline]] std::expected<std::int32_t, Error> set_buffer_size_frames(std::int32_t frames) const noexcept {
        return backend_.set_buffer_size_frames(frames);
    }

private:
    friend class AudioStreamBuilder<T>;
    explicit AudioStream(Implementation stream) noexcept : backend_(stream) {
        static_assert(sizeof(AudioStream) == sizeof(Implementation));
    }
    Implementation backend_;
};

template<backend::media::AudioProvider T>
class [[clang::trivial_abi]] AudioStreamBuilder final {
    using Implementation = typename T::Audio::StreamBuilder;

public:
    using Error = typename Implementation::Error;
    using Configuration = typename Implementation::Configuration;
    using Stream = AudioStream<T>;

    AudioStreamBuilder() noexcept = default;
    [[clang::always_inline]] inline void release() noexcept { backend_.release(); }
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return backend_.valid(); }

    [[nodiscard]] static std::expected<owned<AudioStreamBuilder>, Error> create() noexcept {
        auto builder = Implementation::create();
        if (!builder) return std::unexpected(std::move(builder.error()));
        return owned<AudioStreamBuilder>::adopt(AudioStreamBuilder{builder->detach()});
    }
    [[nodiscard, clang::always_inline]] std::expected<void, Error> configure(const Configuration& config) const noexcept {
        return backend_.configure(config);
    }
    [[nodiscard]] std::expected<owned<Stream>, Error> open() const noexcept {
        auto stream = backend_.open();
        if (!stream) return std::unexpected(std::move(stream.error()));
        return owned<Stream>::adopt(Stream{stream->detach()});
    }

private:
    explicit AudioStreamBuilder(Implementation builder) noexcept : backend_(builder) {
        static_assert(sizeof(AudioStreamBuilder) == sizeof(Implementation));
    }
    Implementation backend_;
};

} // namespace jl::media
