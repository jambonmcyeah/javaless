#include <javaless/backend/ndk/media/audio.hpp>

#include <exception>
#include <utility>

namespace jl::backend::ndk {

std::expected<owned<Audio::StreamBuilder>, std::int32_t> Audio::StreamBuilder::create() noexcept {
    AAudioStreamBuilder* native = nullptr;
    const auto status = AAudio_createStreamBuilder(&native);
    if (status != AAUDIO_OK || !native) return std::unexpected(status);
    return owned<StreamBuilder>::adopt(StreamBuilder{native});
}

void Audio::StreamBuilder::release() noexcept {
    if (auto* native = std::exchange(builder_, nullptr)) {
        if (AAudioStreamBuilder_delete(native) != AAUDIO_OK) std::terminate();
    }
}

std::expected<owned<Audio::Stream>, std::int32_t> Audio::StreamBuilder::open() const noexcept {
    if (!builder_) return std::unexpected(AAUDIO_ERROR_INVALID_HANDLE);
    AAudioStream* native = nullptr;
    const auto status = AAudioStreamBuilder_openStream(builder_, &native);
    if (status != AAUDIO_OK || !native) return std::unexpected(status);
    return owned<Stream>::adopt(Stream{native});
}

void Audio::StreamBuilder::set_direction(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setDirection(builder_, value);
}

void Audio::StreamBuilder::set_format(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setFormat(builder_, value);
}

void Audio::StreamBuilder::set_sharing_mode(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setSharingMode(builder_, value);
}

void Audio::StreamBuilder::set_performance_mode(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setPerformanceMode(builder_, value);
}

void Audio::StreamBuilder::set_usage(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setUsage(builder_, value);
}

void Audio::StreamBuilder::set_content_type(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setContentType(builder_, value);
}

void Audio::StreamBuilder::set_input_preset(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setInputPreset(builder_, value);
}

void Audio::StreamBuilder::set_sample_rate(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setSampleRate(builder_, value);
}

void Audio::StreamBuilder::set_channel_count(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setChannelCount(builder_, value);
}

void Audio::StreamBuilder::set_device_id(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setDeviceId(builder_, value);
}

void Audio::StreamBuilder::set_buffer_capacity_frames(std::int32_t value) const noexcept {
    AAudioStreamBuilder_setBufferCapacityInFrames(builder_, value);
}

std::int32_t Audio::Stream::close() noexcept {
    if (!stream_) return AAUDIO_OK;
    const auto status = AAudioStream_close(stream_);
    if (status == AAUDIO_OK) stream_ = nullptr;
    return status;
}

void Audio::Stream::release() noexcept {
    if (close() != AAUDIO_OK) std::terminate();
}

std::int32_t Audio::Stream::request_start() const noexcept {
    return AAudioStream_requestStart(stream_);
}

std::int32_t Audio::Stream::request_pause() const noexcept {
    return AAudioStream_requestPause(stream_);
}

std::int32_t Audio::Stream::request_flush() const noexcept {
    return AAudioStream_requestFlush(stream_);
}

std::int32_t Audio::Stream::request_stop() const noexcept {
    return AAudioStream_requestStop(stream_);
}

std::int32_t Audio::Stream::read(void* buffer, std::int32_t frames, std::int64_t timeout_nanoseconds) const noexcept {
    return AAudioStream_read(stream_, buffer, frames, timeout_nanoseconds);
}

std::int32_t Audio::Stream::write(const void* buffer, std::int32_t frames, std::int64_t timeout_nanoseconds) const noexcept {
    return AAudioStream_write(stream_, buffer, frames, timeout_nanoseconds);
}

std::int32_t Audio::Stream::wait_for_state_change(std::int32_t input, std::int32_t& next,
                                                std::int64_t timeout_nanoseconds) const noexcept {
    return AAudioStream_waitForStateChange(stream_, input, &next, timeout_nanoseconds);
}

std::int32_t Audio::Stream::get_timestamp(std::int32_t clock, std::int64_t& frame_position,
                                        std::int64_t& time_nanoseconds) const noexcept {
    return AAudioStream_getTimestamp(stream_, static_cast<clockid_t>(clock), &frame_position, &time_nanoseconds);
}

std::int32_t Audio::Stream::set_buffer_size_frames(std::int32_t frames) const noexcept {
    return AAudioStream_setBufferSizeInFrames(stream_, frames);
}

std::int32_t Audio::Stream::state() const noexcept {
    return AAudioStream_getState(stream_);
}

std::int32_t Audio::Stream::direction() const noexcept {
    return AAudioStream_getDirection(stream_);
}

std::int32_t Audio::Stream::format() const noexcept {
    return AAudioStream_getFormat(stream_);
}

std::int32_t Audio::Stream::sharing_mode() const noexcept {
    return AAudioStream_getSharingMode(stream_);
}

std::int32_t Audio::Stream::performance_mode() const noexcept {
    return AAudioStream_getPerformanceMode(stream_);
}

std::int32_t Audio::Stream::sample_rate() const noexcept {
    return AAudioStream_getSampleRate(stream_);
}

std::int32_t Audio::Stream::channel_count() const noexcept {
    return AAudioStream_getChannelCount(stream_);
}

std::int32_t Audio::Stream::device_id() const noexcept {
    return AAudioStream_getDeviceId(stream_);
}

std::int32_t Audio::Stream::frames_per_burst() const noexcept {
    return AAudioStream_getFramesPerBurst(stream_);
}

std::int32_t Audio::Stream::buffer_capacity_frames() const noexcept {
    return AAudioStream_getBufferCapacityInFrames(stream_);
}

std::int32_t Audio::Stream::buffer_size_frames() const noexcept {
    return AAudioStream_getBufferSizeInFrames(stream_);
}

std::int32_t Audio::Stream::xrun_count() const noexcept {
    return AAudioStream_getXRunCount(stream_);
}

std::int64_t Audio::Stream::frames_read() const noexcept {
    return AAudioStream_getFramesRead(stream_);
}

std::int64_t Audio::Stream::frames_written() const noexcept {
    return AAudioStream_getFramesWritten(stream_);
}

} // namespace jl::backend::ndk
