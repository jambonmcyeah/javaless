#pragma once

#include <javaless/backend/value_types.hpp>
#include <javaless/core/owned.hpp>

#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>

namespace jl::backend::media {

template<class T>
concept Direction = ClosedCode<T> && requires {
    { T::playback() } noexcept -> std::same_as<T>;
    { T::capture() } noexcept -> std::same_as<T>;
};
template<class T>
concept SampleFormat = ClosedCode<T> && requires {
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
concept Error = requires(const T& error) {
    typename T::Code;
    requires backend::ErrorCode<typename T::Code>;
    { T::Code::disconnected() } noexcept -> std::same_as<typename T::Code>;
    { T::Code::timed_out() } noexcept -> std::same_as<typename T::Code>;
    { T::Code::unavailable() } noexcept -> std::same_as<typename T::Code>;
    { error.code } -> std::same_as<const typename T::Code&>;
    { error.native_code } -> std::same_as<const std::int32_t&>;
    { error.operation } -> std::same_as<const std::string_view&>;
    { error.message() } noexcept -> std::same_as<std::string_view>;
};
template<class T>
concept Configuration = std::is_nothrow_default_constructible_v<T> && requires(T& value) {
    typename T::Direction;
    typename T::Format;
    typename T::SharingMode;
    typename T::PerformanceMode;
    typename T::Usage;
    typename T::ContentType;
    typename T::InputPreset;
    requires Direction<typename T::Direction>;
    requires SampleFormat<typename T::Format>;
    requires SharingMode<typename T::SharingMode>;
    requires PerformanceMode<typename T::PerformanceMode>;
    requires Usage<typename T::Usage>;
    requires ContentType<typename T::ContentType>;
    requires InputPreset<typename T::InputPreset>;
    { value.direction } -> std::same_as<typename T::Direction&>;
    { value.format } -> std::same_as<std::optional<typename T::Format>&>;
    { value.sharing_mode } -> std::same_as<typename T::SharingMode&>;
    { value.performance_mode } -> std::same_as<typename T::PerformanceMode&>;
    { value.usage } -> std::same_as<typename T::Usage&>;
    { value.content_type } -> std::same_as<typename T::ContentType&>;
    { value.input_preset } -> std::same_as<typename T::InputPreset&>;
    { value.sample_rate_hz } -> std::same_as<std::optional<std::int32_t>&>;
    { value.channel_count } -> std::same_as<std::optional<std::int32_t>&>;
    { value.device_id } -> std::same_as<std::optional<std::int32_t>&>;
    { value.buffer_capacity_frames } -> std::same_as<std::optional<std::int32_t>&>;
};
template<class T>
concept Properties = requires(T& value) {
    typename T::Direction;
    typename T::Format;
    typename T::SharingMode;
    typename T::PerformanceMode;
    requires Direction<typename T::Direction>;
    requires SampleFormat<typename T::Format>;
    requires SharingMode<typename T::SharingMode>;
    requires PerformanceMode<typename T::PerformanceMode>;
    { value.direction } -> std::same_as<typename T::Direction&>;
    { value.format } -> std::same_as<typename T::Format&>;
    { value.sharing_mode } -> std::same_as<typename T::SharingMode&>;
    { value.performance_mode } -> std::same_as<typename T::PerformanceMode&>;
    { value.sample_rate_hz } -> std::same_as<std::int32_t&>;
    { value.channel_count } -> std::same_as<std::int32_t&>;
    { value.device_id } -> std::same_as<std::int32_t&>;
    { value.frames_per_burst } -> std::same_as<std::int32_t&>;
    { value.buffer_capacity_frames } -> std::same_as<std::int32_t&>;
    { value.buffer_size_frames } -> std::same_as<std::int32_t&>;
    { value.xrun_count } -> std::same_as<std::int32_t&>;
    { value.frames_read } -> std::same_as<std::int64_t&>;
    { value.frames_written } -> std::same_as<std::int64_t&>;
};
template<class T>
concept Timestamp = requires(T& value) {
    { value.frame_position } -> std::same_as<std::int64_t&>;
    { value.time_nanoseconds } -> std::same_as<std::int64_t&>;
};

template<class T>
concept Stream = Reference<T> && requires {
    typename T::Error;
    typename T::Properties;
    typename T::State;
    typename T::Clock;
    typename T::Timestamp;
    requires Error<typename T::Error>;
    requires Properties<typename T::Properties>;
    requires State<typename T::State>;
    requires Clock<typename T::Clock>;
    requires Timestamp<typename T::Timestamp>;
} && requires(T& stream, const T& view, std::span<std::byte> input,
              std::span<const std::byte> output, std::int32_t frames,
              std::chrono::nanoseconds timeout, typename T::State state,
              typename T::Clock clock) {
    { view.valid() } noexcept -> std::same_as<bool>;
    { stream.close() } noexcept -> std::same_as<std::expected<void, typename T::Error>>;
    { view.request_start() } noexcept -> std::same_as<std::expected<void, typename T::Error>>;
    { view.request_pause() } noexcept -> std::same_as<std::expected<void, typename T::Error>>;
    { view.request_flush() } noexcept -> std::same_as<std::expected<void, typename T::Error>>;
    { view.request_stop() } noexcept -> std::same_as<std::expected<void, typename T::Error>>;
    { view.read(input, frames, timeout) } noexcept -> std::same_as<std::expected<std::int32_t, typename T::Error>>;
    { view.write(output, frames, timeout) } noexcept -> std::same_as<std::expected<std::int32_t, typename T::Error>>;
    { view.state() } noexcept -> std::same_as<std::expected<typename T::State, typename T::Error>>;
    { view.wait_for_state_change(state, timeout) } noexcept -> std::same_as<std::expected<typename T::State, typename T::Error>>;
    { view.timestamp(clock) } noexcept -> std::same_as<std::expected<typename T::Timestamp, typename T::Error>>;
    { view.properties() } noexcept -> std::same_as<std::expected<typename T::Properties, typename T::Error>>;
    { view.set_buffer_size_frames(frames) } noexcept -> std::same_as<std::expected<std::int32_t, typename T::Error>>;
};

template<class T>
concept StreamBuilder = Reference<T> && requires {
    typename T::Error;
    typename T::Configuration;
    typename T::Stream;
    requires Error<typename T::Error>;
    requires Configuration<typename T::Configuration>;
    requires Stream<typename T::Stream>;
    requires std::same_as<typename T::Error, typename T::Stream::Error>;
    requires std::same_as<typename T::Configuration::Direction, typename T::Stream::Properties::Direction>;
    requires std::same_as<typename T::Configuration::Format, typename T::Stream::Properties::Format>;
    requires std::same_as<typename T::Configuration::SharingMode, typename T::Stream::Properties::SharingMode>;
    requires std::same_as<typename T::Configuration::PerformanceMode, typename T::Stream::Properties::PerformanceMode>;
} && requires(const T& builder, const typename T::Configuration& configuration) {
    { T::create() } noexcept -> std::same_as<std::expected<owned<T>, typename T::Error>>;
    { builder.valid() } noexcept -> std::same_as<bool>;
    { builder.configure(configuration) } noexcept -> std::same_as<std::expected<void, typename T::Error>>;
    { builder.open() } noexcept -> std::same_as<std::expected<owned<typename T::Stream>, typename T::Error>>;
};

// A provider selects an audio module, not a builder instance. Codes and value
// types belong to that module; its resource operations must use those exports.
template<class T>
concept Audio = requires {
    typename T::StreamBuilder;
    requires StreamBuilder<typename T::StreamBuilder>;
    typename T::Stream;
    requires std::same_as<typename T::Stream, typename T::StreamBuilder::Stream>;
    typename T::Error;
    requires std::same_as<typename T::Error, typename T::StreamBuilder::Error>;
    typename T::Configuration;
    requires std::same_as<typename T::Configuration, typename T::StreamBuilder::Configuration>;
    typename T::Properties;
    requires std::same_as<typename T::Properties, typename T::Stream::Properties>;
    typename T::Direction;
    requires std::same_as<typename T::Direction, typename T::Configuration::Direction>;
    typename T::Format;
    requires std::same_as<typename T::Format, typename T::Configuration::Format>;
    typename T::SharingMode;
    requires std::same_as<typename T::SharingMode, typename T::Configuration::SharingMode>;
    typename T::PerformanceMode;
    requires std::same_as<typename T::PerformanceMode, typename T::Configuration::PerformanceMode>;
    typename T::Usage;
    requires std::same_as<typename T::Usage, typename T::Configuration::Usage>;
    typename T::ContentType;
    requires std::same_as<typename T::ContentType, typename T::Configuration::ContentType>;
    typename T::InputPreset;
    requires std::same_as<typename T::InputPreset, typename T::Configuration::InputPreset>;
    typename T::State;
    requires std::same_as<typename T::State, typename T::Stream::State>;
    typename T::Clock;
    requires std::same_as<typename T::Clock, typename T::Stream::Clock>;
    typename T::Timestamp;
    requires std::same_as<typename T::Timestamp, typename T::Stream::Timestamp>;
};

template<class T>
concept AudioProvider = requires {
    typename T::Audio;
    requires Audio<typename T::Audio>;
};

} // namespace jl::backend::media
