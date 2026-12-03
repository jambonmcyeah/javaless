#pragma once

#include <javaless/core/owned.hpp>

#include <concepts>
#include <cstdint>
#include <expected>
#include <type_traits>

namespace jl::backend::media {

// This seam mirrors native operations. It does not require a backend to own
// frontend configuration, closed codes, convenience records or validation.
template<class T>
concept NativeValues = requires {
    { T::ok } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::ok>;
    { T::unspecified } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::unspecified>;
    { T::format_unspecified } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::format_unspecified>;
    { T::error_disconnected } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_disconnected>;
    { T::error_illegal_argument } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_illegal_argument>;
    { T::error_null } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_null>;
    { T::error_out_of_range } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_out_of_range>;
    { T::error_invalid_state } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_invalid_state>;
    { T::error_invalid_handle } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_invalid_handle>;
    { T::error_unimplemented } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_unimplemented>;
    { T::error_invalid_format } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_invalid_format>;
    { T::error_invalid_rate } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_invalid_rate>;
    { T::error_timeout } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_timeout>;
    { T::error_unavailable } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_unavailable>;
    { T::error_no_free_handles } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_no_free_handles>;
    { T::error_no_memory } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_no_memory>;
    { T::error_would_block } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_would_block>;
    { T::error_no_service } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::error_no_service>;
    { T::direction_playback } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::direction_playback>;
    { T::direction_capture } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::direction_capture>;
    { T::format_i16 } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::format_i16>;
    { T::format_float } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::format_float>;
    { T::format_i24 } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::format_i24>;
    { T::format_i32 } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::format_i32>;
    { T::sharing_shared } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::sharing_shared>;
    { T::sharing_exclusive } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::sharing_exclusive>;
    { T::performance_none } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::performance_none>;
    { T::performance_power_saving } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::performance_power_saving>;
    { T::performance_low_latency } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::performance_low_latency>;
    { T::usage_media } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::usage_media>;
    { T::usage_game } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::usage_game>;
    { T::usage_voice_communication } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::usage_voice_communication>;
    { T::content_speech } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::content_speech>;
    { T::content_music } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::content_music>;
    { T::content_movie } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::content_movie>;
    { T::content_sonification } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::content_sonification>;
    { T::preset_generic } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::preset_generic>;
    { T::preset_camcorder } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::preset_camcorder>;
    { T::preset_voice_recognition } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::preset_voice_recognition>;
    { T::preset_voice_communication } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::preset_voice_communication>;
    { T::preset_unprocessed } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::preset_unprocessed>;
    { T::preset_voice_performance } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::preset_voice_performance>;
    { T::clock_monotonic } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::clock_monotonic>;
    { T::clock_boottime } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::clock_boottime>;
    { T::state_uninitialized } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_uninitialized>;
    { T::state_unknown } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_unknown>;
    { T::state_open } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_open>;
    { T::state_starting } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_starting>;
    { T::state_started } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_started>;
    { T::state_pausing } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_pausing>;
    { T::state_paused } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_paused>;
    { T::state_flushing } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_flushing>;
    { T::state_flushed } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_flushed>;
    { T::state_stopping } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_stopping>;
    { T::state_stopped } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_stopped>;
    { T::state_closing } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_closing>;
    { T::state_closed } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_closed>;
    { T::state_disconnected } -> std::same_as<const std::int32_t&>;
    typename std::integral_constant<std::int32_t, T::state_disconnected>;
};

template<class T>
concept Stream = Reference<T> && requires(T& stream, const T& view, void* input,
        const void* output, std::int32_t value, std::int32_t& next,
        std::int64_t timeout, std::int64_t& position, std::int64_t& time) {
    { view.valid() } noexcept -> std::same_as<bool>;
    { stream.close() } noexcept -> std::same_as<std::int32_t>;
    { view.request_start() } noexcept -> std::same_as<std::int32_t>;
    { view.request_pause() } noexcept -> std::same_as<std::int32_t>;
    { view.request_flush() } noexcept -> std::same_as<std::int32_t>;
    { view.request_stop() } noexcept -> std::same_as<std::int32_t>;
    { view.read(input, value, timeout) } noexcept -> std::same_as<std::int32_t>;
    { view.write(output, value, timeout) } noexcept -> std::same_as<std::int32_t>;
    { view.wait_for_state_change(value, next, timeout) } noexcept -> std::same_as<std::int32_t>;
    { view.get_timestamp(value, position, time) } noexcept -> std::same_as<std::int32_t>;
    { view.set_buffer_size_frames(value) } noexcept -> std::same_as<std::int32_t>;
    { view.state() } noexcept -> std::same_as<std::int32_t>;
    { view.direction() } noexcept -> std::same_as<std::int32_t>;
    { view.format() } noexcept -> std::same_as<std::int32_t>;
    { view.sharing_mode() } noexcept -> std::same_as<std::int32_t>;
    { view.performance_mode() } noexcept -> std::same_as<std::int32_t>;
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

template<class T, class S>
concept StreamBuilder = Reference<T> && Stream<S> && requires(const T& builder, std::int32_t value) {
    { T::create() } noexcept -> std::same_as<std::expected<owned<T>, std::int32_t>>;
    { builder.valid() } noexcept -> std::same_as<bool>;
    { builder.open() } noexcept -> std::same_as<std::expected<owned<S>, std::int32_t>>;
    { builder.set_direction(value) } noexcept -> std::same_as<void>;
    { builder.set_format(value) } noexcept -> std::same_as<void>;
    { builder.set_sharing_mode(value) } noexcept -> std::same_as<void>;
    { builder.set_performance_mode(value) } noexcept -> std::same_as<void>;
    { builder.set_usage(value) } noexcept -> std::same_as<void>;
    { builder.set_content_type(value) } noexcept -> std::same_as<void>;
    { builder.set_input_preset(value) } noexcept -> std::same_as<void>;
    { builder.set_sample_rate(value) } noexcept -> std::same_as<void>;
    { builder.set_channel_count(value) } noexcept -> std::same_as<void>;
    { builder.set_device_id(value) } noexcept -> std::same_as<void>;
    { builder.set_buffer_capacity_frames(value) } noexcept -> std::same_as<void>;
};

template<class T>
concept Audio = NativeValues<T> && requires {
    typename T::Stream;
    typename T::StreamBuilder;
    requires StreamBuilder<typename T::StreamBuilder, typename T::Stream>;
};

template<class T>
concept AudioProvider = requires {
    typename T::Audio;
    requires Audio<typename T::Audio>;
};

} // namespace jl::backend::media
