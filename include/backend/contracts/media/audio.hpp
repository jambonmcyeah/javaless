#pragma once

#include <backend/contracts/value_types.hpp>
#include <core/owned.hpp>

#include <concepts>
#include <cstdint>
#include <expected>

namespace backend::contracts::media::Audio {

// Native enums remain closed factory classes at this seam. Factory call shape
// is checked without requiring constant evaluation; runtime factories are valid.
template<class T>
concept Direction = ClosedCode<T> && requires {
    { T::playback() } noexcept -> std::same_as<T>;
    { T::capture() } noexcept -> std::same_as<T>;
};

template<class T>
concept Format = ClosedCode<T> && requires {
    { T::unspecified() } noexcept -> std::same_as<T>;
    { T::invalid() } noexcept -> std::same_as<T>;
    { T::signed_i16() } noexcept -> std::same_as<T>;
    { T::float32() } noexcept -> std::same_as<T>;
    { T::packed_i24() } noexcept -> std::same_as<T>;
    { T::signed_i32() } noexcept -> std::same_as<T>;
};

template<class T>
concept SharingMode = ClosedCode<T> && requires {
    { T::shared() } noexcept -> std::same_as<T>;
    { T::exclusive() } noexcept -> std::same_as<T>;
};

template<class T>
concept PerformanceMode = ClosedCode<T> && requires {
    { T::none() } noexcept -> std::same_as<T>;
    { T::power_saving() } noexcept -> std::same_as<T>;
    { T::low_latency() } noexcept -> std::same_as<T>;
};

template<class T>
concept Usage = ClosedCode<T> && requires {
    { T::media() } noexcept -> std::same_as<T>;
    { T::game() } noexcept -> std::same_as<T>;
    { T::voice_communication() } noexcept -> std::same_as<T>;
};

template<class T>
concept ContentType = ClosedCode<T> && requires {
    { T::speech() } noexcept -> std::same_as<T>;
    { T::music() } noexcept -> std::same_as<T>;
    { T::movie() } noexcept -> std::same_as<T>;
    { T::sonification() } noexcept -> std::same_as<T>;
};

template<class T>
concept InputPreset = ClosedCode<T> && requires {
    { T::generic() } noexcept -> std::same_as<T>;
    { T::camcorder() } noexcept -> std::same_as<T>;
    { T::voice_recognition() } noexcept -> std::same_as<T>;
    { T::voice_communication() } noexcept -> std::same_as<T>;
    { T::unprocessed() } noexcept -> std::same_as<T>;
    { T::voice_performance() } noexcept -> std::same_as<T>;
};

template<class T>
concept State = ClosedCode<T> && requires {
    { T::uninitialized() } noexcept -> std::same_as<T>;
    { T::unknown() } noexcept -> std::same_as<T>;
    { T::open() } noexcept -> std::same_as<T>;
    { T::starting() } noexcept -> std::same_as<T>;
    { T::started() } noexcept -> std::same_as<T>;
    { T::pausing() } noexcept -> std::same_as<T>;
    { T::paused() } noexcept -> std::same_as<T>;
    { T::flushing() } noexcept -> std::same_as<T>;
    { T::flushed() } noexcept -> std::same_as<T>;
    { T::stopping() } noexcept -> std::same_as<T>;
    { T::stopped() } noexcept -> std::same_as<T>;
    { T::closing() } noexcept -> std::same_as<T>;
    { T::closed() } noexcept -> std::same_as<T>;
    { T::disconnected() } noexcept -> std::same_as<T>;
};

template<class T>
concept Clock = ClosedCode<T> && requires {
    { T::monotonic() } noexcept -> std::same_as<T>;
    { T::boottime() } noexcept -> std::same_as<T>;
};

template<class T>
concept Status = ClosedCode<T> && requires(const T& value) {
    { T::ok() } noexcept -> std::same_as<T>;
    { T::disconnected() } noexcept -> std::same_as<T>;
    { T::illegal_argument() } noexcept -> std::same_as<T>;
    { T::internal() } noexcept -> std::same_as<T>;
    { T::invalid_state() } noexcept -> std::same_as<T>;
    { T::invalid_handle() } noexcept -> std::same_as<T>;
    { T::unimplemented() } noexcept -> std::same_as<T>;
    { T::unavailable() } noexcept -> std::same_as<T>;
    { T::no_free_handles() } noexcept -> std::same_as<T>;
    { T::no_memory() } noexcept -> std::same_as<T>;
    { T::null_value() } noexcept -> std::same_as<T>;
    { T::timeout() } noexcept -> std::same_as<T>;
    { T::would_block() } noexcept -> std::same_as<T>;
    { T::invalid_format() } noexcept -> std::same_as<T>;
    { T::out_of_range() } noexcept -> std::same_as<T>;
    { T::no_service() } noexcept -> std::same_as<T>;
    { T::invalid_rate() } noexcept -> std::same_as<T>;
    { value.native_code() } noexcept -> std::same_as<std::int32_t>;
};

template<class T>
concept Codes = requires {
    typename T::Direction;
    requires Direction<typename T::Direction>;
    typename T::Format;
    requires Format<typename T::Format>;
    typename T::SharingMode;
    requires SharingMode<typename T::SharingMode>;
    typename T::PerformanceMode;
    requires PerformanceMode<typename T::PerformanceMode>;
    typename T::Usage;
    requires Usage<typename T::Usage>;
    typename T::ContentType;
    requires ContentType<typename T::ContentType>;
    typename T::InputPreset;
    requires InputPreset<typename T::InputPreset>;
    typename T::State;
    requires State<typename T::State>;
    typename T::Clock;
    requires Clock<typename T::Clock>;
    typename T::Status;
    requires Status<typename T::Status>;
    { T::unspecified } -> std::same_as<const std::int32_t&>;
};

template<class T, class A>
concept Stream = core::Reference<T> && Codes<A> && requires(T& stream, const T& view, void* input,
        const void* output, std::int32_t value, typename A::State state, typename A::State& next,
        typename A::Clock clock, std::int64_t timeout, std::int64_t& position, std::int64_t& time) {
    { view.valid() } noexcept -> std::same_as<bool>;
    { stream.close() } noexcept -> std::same_as<typename A::Status>;
    { view.request_start() } noexcept -> std::same_as<typename A::Status>;
    { view.request_pause() } noexcept -> std::same_as<typename A::Status>;
    { view.request_flush() } noexcept -> std::same_as<typename A::Status>;
    { view.request_stop() } noexcept -> std::same_as<typename A::Status>;
    { view.read(input, value, timeout) } noexcept -> std::same_as<std::expected<std::int32_t, typename A::Status>>;
    { view.write(output, value, timeout) } noexcept -> std::same_as<std::expected<std::int32_t, typename A::Status>>;
    { view.wait_for_state_change(state, next, timeout) } noexcept -> std::same_as<typename A::Status>;
    { view.get_timestamp(clock, position, time) } noexcept -> std::same_as<typename A::Status>;
    { view.set_buffer_size_frames(value) } noexcept -> std::same_as<std::expected<std::int32_t, typename A::Status>>;
    { view.state() } noexcept -> std::same_as<typename A::State>;
    { view.direction() } noexcept -> std::same_as<typename A::Direction>;
    { view.format() } noexcept -> std::same_as<typename A::Format>;
    { view.sharing_mode() } noexcept -> std::same_as<typename A::SharingMode>;
    { view.performance_mode() } noexcept -> std::same_as<typename A::PerformanceMode>;
    { view.sample_rate() } noexcept -> std::same_as<std::int32_t>;
    { view.channel_count() } noexcept -> std::same_as<std::int32_t>;
    { view.device_id() } noexcept -> std::same_as<std::int32_t>;
    { view.frames_per_burst() } noexcept -> std::same_as<std::int32_t>;
    { view.buffer_capacity_frames() } noexcept -> std::same_as<std::int32_t>;
    { view.buffer_size_frames() } noexcept -> std::same_as<std::int32_t>;
    { view.xrun_count() } noexcept -> std::same_as<std::int32_t>;
    { view.frames_read() } noexcept -> std::same_as<std::int64_t>;
    { view.frames_written() } noexcept -> std::same_as<std::int64_t>;
};

template<class T, class A>
concept StreamBuilder = core::Reference<T> && Codes<A> && requires {
    typename A::Stream;
    requires Stream<typename A::Stream, A>;
} && requires(const T& builder, std::int32_t value,
        typename A::Direction direction, typename A::Format format,
        typename A::SharingMode sharing, typename A::PerformanceMode performance,
        typename A::Usage usage, typename A::ContentType content, typename A::InputPreset preset) {
    { T::create() } noexcept -> std::same_as<std::expected<core::owned<T>, typename A::Status>>;
    { builder.valid() } noexcept -> std::same_as<bool>;
    { builder.open() } noexcept -> std::same_as<std::expected<core::owned<typename A::Stream>, typename A::Status>>;
    { builder.set_direction(direction) } noexcept -> std::same_as<void>;
    { builder.set_format(format) } noexcept -> std::same_as<void>;
    { builder.set_sharing_mode(sharing) } noexcept -> std::same_as<void>;
    { builder.set_performance_mode(performance) } noexcept -> std::same_as<void>;
    { builder.set_usage(usage) } noexcept -> std::same_as<void>;
    { builder.set_content_type(content) } noexcept -> std::same_as<void>;
    { builder.set_input_preset(preset) } noexcept -> std::same_as<void>;
    { builder.set_sample_rate(value) } noexcept -> std::same_as<void>;
    { builder.set_channel_count(value) } noexcept -> std::same_as<void>;
    { builder.set_device_id(value) } noexcept -> std::same_as<void>;
    { builder.set_buffer_capacity_frames(value) } noexcept -> std::same_as<void>;
};

template<class T>
concept Component = Codes<T> && requires {
    typename T::Stream;
    typename T::StreamBuilder;
    requires StreamBuilder<typename T::StreamBuilder, T>;
};

template<class T>
concept Provider = requires {
    typename T::Audio;
    requires Component<typename T::Audio>;
};

} // namespace backend::contracts::media::Audio
