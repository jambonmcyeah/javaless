#pragma once

#include <javaless/backend/media/audio.hpp>
#include <javaless/backend/media/audio_types.hpp>

#include <aaudio/AAudio.h>

namespace jl::backend::ndk {

class AudioStreamBuilder;

// Pointer-sized identity views. Copies never extend lifetimes. The associated
// owned value must outlive all borrows and serialize close against every use.
class [[clang::trivial_abi]] AudioStream final {
public:
    using Error = media::AudioError;
    using Properties = media::AudioProperties;
    using State = media::AudioState;
    using Clock = media::AudioClock;
    using Timestamp = media::AudioTimestamp;

    AudioStream() noexcept = default;
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return stream_ != nullptr; }
    [[nodiscard, clang::always_inline]] AAudioStream* native_handle() const noexcept { return stream_; }

    // On failure close retains this view so the ownership obligation can be
    // retried. On success every alias is invalid. Call on a detached owner.
    [[nodiscard]] std::expected<void, Error> close() noexcept;
    // Cleanup failure is fatal: it means AAudio rejected safe destruction.
    // No callbacks are registered by this API; concurrent close is forbidden.
    void release() noexcept;
    [[nodiscard]] std::expected<void, Error> request_start() const noexcept;
    [[nodiscard]] std::expected<void, Error> request_pause() const noexcept;
    [[nodiscard]] std::expected<void, Error> request_flush() const noexcept;
    [[nodiscard]] std::expected<void, Error> request_stop() const noexcept;
    [[nodiscard]] std::expected<std::int32_t, Error> read(std::span<std::byte> buffer,
        std::int32_t frames, std::chrono::nanoseconds timeout) const noexcept;
    [[nodiscard]] std::expected<std::int32_t, Error> write(std::span<const std::byte> buffer,
        std::int32_t frames, std::chrono::nanoseconds timeout) const noexcept;
    // Cached client state; wait_for_state_change(State::unknown(), 0ns)
    // asks AAudio to refresh service-driven state without blocking.
    [[nodiscard]] std::expected<State, Error> state() const noexcept;
    [[nodiscard]] std::expected<State, Error> wait_for_state_change(State input,
        std::chrono::nanoseconds timeout) const noexcept;
    [[nodiscard]] std::expected<Timestamp, Error> timestamp(Clock clock) const noexcept;
    [[nodiscard]] std::expected<Properties, Error> properties() const noexcept;
    [[nodiscard]] std::expected<std::int32_t, Error> set_buffer_size_frames(std::int32_t frames) const noexcept;

private:
    friend class AudioStreamBuilder;
    explicit AudioStream(AAudioStream* stream) noexcept : stream_(stream) {}
    AAudioStream* stream_ = nullptr;
};

class [[clang::trivial_abi]] AudioStreamBuilder final {
public:
    using Error = media::AudioError;
    using Configuration = media::AudioConfiguration;
    using Stream = AudioStream;

    AudioStreamBuilder() noexcept = default;
    [[nodiscard]] static std::expected<owned<AudioStreamBuilder>, Error> create() noexcept;
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return builder_ != nullptr; }
    [[nodiscard, clang::always_inline]] AAudioStreamBuilder* native_handle() const noexcept { return builder_; }
    void release() noexcept;
    // All numeric validation precedes mutation. Native open validates device
    // support; an accepted request does not promise the actual configuration.
    [[nodiscard]] std::expected<void, Error> configure(const Configuration& configuration) const noexcept;
    [[nodiscard]] std::expected<owned<Stream>, Error> open() const noexcept;

private:
    explicit AudioStreamBuilder(AAudioStreamBuilder* builder) noexcept : builder_(builder) {}
    AAudioStreamBuilder* builder_ = nullptr;
};

// Compile-time module: no provider object, allocation, or runtime dispatch.
struct Audio {
    using StreamBuilder = AudioStreamBuilder;
    using Stream = AudioStream;
    using Error = media::AudioError;
    using Configuration = media::AudioConfiguration;
    using Properties = media::AudioProperties;
    using Direction = media::AudioDirection;
    using Format = media::AudioSampleFormat;
    using SharingMode = media::AudioSharingMode;
    using PerformanceMode = media::AudioPerformanceMode;
    using Usage = media::AudioUsage;
    using ContentType = media::AudioContentType;
    using InputPreset = media::AudioInputPreset;
    using State = media::AudioState;
    using Clock = media::AudioClock;
    using Timestamp = media::AudioTimestamp;
};

static_assert(media::Audio<Audio>);
static_assert(sizeof(AudioStreamBuilder) == sizeof(AAudioStreamBuilder*));
static_assert(sizeof(AudioStream) == sizeof(AAudioStream*));

} // namespace jl::backend::ndk
