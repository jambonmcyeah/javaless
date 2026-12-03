#include <backend/ndk/media/audio.hpp>

#include <exception>
#include <utility>

namespace backend::ndk::media {

std::expected<core::owned<Audio::StreamBuilder>, Audio::Status> Audio::StreamBuilder::create() noexcept {
    AAudioStreamBuilder* native = nullptr;
    const auto status = AAudio_createStreamBuilder(&native);
    if (status != AAUDIO_OK || !native) return std::unexpected(Status{status});
    return core::owned<StreamBuilder>::adopt(StreamBuilder{native});
}

void Audio::StreamBuilder::release() noexcept {
    if (auto* native = std::exchange(builder_, nullptr)) {
        if (AAudioStreamBuilder_delete(native) != AAUDIO_OK) std::terminate();
    }
}

std::expected<core::owned<Audio::Stream>, Audio::Status> Audio::StreamBuilder::open() const noexcept {
    if (!builder_) return std::unexpected(Status::invalid_handle());
    AAudioStream* native = nullptr;
    const auto status = AAudioStreamBuilder_openStream(builder_, &native);
    if (status != AAUDIO_OK || !native) return std::unexpected(Status{status});
    return core::owned<Stream>::adopt(Stream{native});
}

void Audio::StreamBuilder::set_direction(Direction value) const noexcept {
    AAudioStreamBuilder_setDirection(builder_, value.value_);
}

void Audio::StreamBuilder::set_format(Format value) const noexcept {
    AAudioStreamBuilder_setFormat(builder_, value.value_);
}

void Audio::StreamBuilder::set_sharing_mode(SharingMode value) const noexcept {
    AAudioStreamBuilder_setSharingMode(builder_, value.value_);
}

void Audio::StreamBuilder::set_performance_mode(PerformanceMode value) const noexcept {
    AAudioStreamBuilder_setPerformanceMode(builder_, value.value_);
}

void Audio::StreamBuilder::set_usage(Usage value) const noexcept {
    AAudioStreamBuilder_setUsage(builder_, value.value_);
}

void Audio::StreamBuilder::set_content_type(ContentType value) const noexcept {
    AAudioStreamBuilder_setContentType(builder_, value.value_);
}

void Audio::StreamBuilder::set_input_preset(InputPreset value) const noexcept {
    AAudioStreamBuilder_setInputPreset(builder_, value.value_);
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

Audio::Status Audio::Stream::close() noexcept {
    if (!stream_) return Status::ok();
    const auto status = AAudioStream_close(stream_);
    if (status == AAUDIO_OK) stream_ = nullptr;
    return Status{status};
}

void Audio::Stream::release() noexcept {
    if (close() != Status::ok()) std::terminate();
}

Audio::Status Audio::Stream::request_start() const noexcept {
    return Status{AAudioStream_requestStart(stream_)};
}

Audio::Status Audio::Stream::request_pause() const noexcept {
    return Status{AAudioStream_requestPause(stream_)};
}

Audio::Status Audio::Stream::request_flush() const noexcept {
    return Status{AAudioStream_requestFlush(stream_)};
}

Audio::Status Audio::Stream::request_stop() const noexcept {
    return Status{AAudioStream_requestStop(stream_)};
}

std::expected<std::int32_t, Audio::Status> Audio::Stream::read(void* buffer, std::int32_t frames, std::int64_t timeout_nanoseconds) const noexcept {
    const auto result = AAudioStream_read(stream_, buffer, frames, timeout_nanoseconds);
    if (result < 0) return std::unexpected(Status{result});
    return result;
}

std::expected<std::int32_t, Audio::Status> Audio::Stream::write(const void* buffer, std::int32_t frames, std::int64_t timeout_nanoseconds) const noexcept {
    const auto result = AAudioStream_write(stream_, buffer, frames, timeout_nanoseconds);
    if (result < 0) return std::unexpected(Status{result});
    return result;
}

Audio::Status Audio::Stream::wait_for_state_change(State input, State& next,
                                                std::int64_t timeout_nanoseconds) const noexcept {
    auto native_next = next.value_;
    const auto status = AAudioStream_waitForStateChange(stream_, input.value_, &native_next, timeout_nanoseconds);
    next = State{native_next};
    return Status{status};
}

Audio::Status Audio::Stream::get_timestamp(Clock clock, std::int64_t& frame_position,
                                        std::int64_t& time_nanoseconds) const noexcept {
    return Status{AAudioStream_getTimestamp(stream_, static_cast<clockid_t>(clock.value_), &frame_position, &time_nanoseconds)};
}

std::expected<std::int32_t, Audio::Status> Audio::Stream::set_buffer_size_frames(std::int32_t frames) const noexcept {
    const auto result = AAudioStream_setBufferSizeInFrames(stream_, frames);
    if (result < 0) return std::unexpected(Status{result});
    return result;
}

Audio::State Audio::Stream::state() const noexcept {
    return State{AAudioStream_getState(stream_)};
}

Audio::Direction Audio::Stream::direction() const noexcept {
    return Direction{AAudioStream_getDirection(stream_)};
}

Audio::Format Audio::Stream::format() const noexcept {
    return Format{AAudioStream_getFormat(stream_)};
}

Audio::SharingMode Audio::Stream::sharing_mode() const noexcept {
    return SharingMode{AAudioStream_getSharingMode(stream_)};
}

Audio::PerformanceMode Audio::Stream::performance_mode() const noexcept {
    return PerformanceMode{AAudioStream_getPerformanceMode(stream_)};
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

} // namespace backend::ndk::media
