// Compile with Clang -O2 -S against actual NDK headers; compare view ABI.
// Public control/I/O methods add checked frontend policy to raw native calls.
#include <sdk/media/audio.hpp>

using NativeAudio = backend::ndk::media::Audio;
using NativeBuilder = NativeAudio::StreamBuilder;
using NativeStream = backend::ndk::media::Audio::Stream;
using Audio = sdk::media::Audio<>;
using FrontBuilder = Audio::StreamBuilder;
using FrontStream = Audio::Stream;

static_assert(sizeof(NativeBuilder) == sizeof(void*));
static_assert(sizeof(NativeStream) == sizeof(void*));
static_assert(sizeof(FrontBuilder) == sizeof(void*));
static_assert(sizeof(FrontStream) == sizeof(void*));
static_assert(sizeof(core::owned<FrontStream>) == sizeof(void*));

[[gnu::noinline]] NativeBuilder native_builder_identity(NativeBuilder value) noexcept { return value; }
[[gnu::noinline]] FrontBuilder frontend_builder_identity(FrontBuilder value) noexcept { return value; }
[[gnu::noinline]] NativeStream native_stream_identity(NativeStream value) noexcept { return value; }
[[gnu::noinline]] FrontStream frontend_stream_identity(FrontStream value) noexcept { return value; }
[[gnu::noinline]] bool native_stream_valid(NativeStream value) noexcept { return value.valid(); }
[[gnu::noinline]] bool frontend_stream_valid(FrontStream value) noexcept { return value.valid(); }

// Closed native codes contain exactly the underlying 32-bit C value.
static_assert(sizeof(NativeAudio::Direction) == sizeof(std::int32_t));
static_assert(sizeof(NativeAudio::Format) == sizeof(std::int32_t));
static_assert(sizeof(NativeAudio::SharingMode) == sizeof(std::int32_t));
static_assert(sizeof(NativeAudio::PerformanceMode) == sizeof(std::int32_t));
static_assert(sizeof(NativeAudio::Usage) == sizeof(std::int32_t));
static_assert(sizeof(NativeAudio::ContentType) == sizeof(std::int32_t));
static_assert(sizeof(NativeAudio::InputPreset) == sizeof(std::int32_t));
static_assert(sizeof(NativeAudio::State) == sizeof(std::int32_t));
static_assert(sizeof(NativeAudio::Clock) == sizeof(std::int32_t));
static_assert(sizeof(NativeAudio::Status) == sizeof(std::int32_t));

[[gnu::noinline]] std::int32_t raw_code_identity(std::int32_t value) noexcept { return value; }
[[gnu::noinline]] NativeAudio::Format typed_format_identity(NativeAudio::Format value) noexcept { return value; }
[[gnu::noinline]] NativeAudio::Status typed_status_identity(NativeAudio::Status value) noexcept { return value; }
[[gnu::noinline]] std::int32_t raw_format_factory() noexcept { return AAUDIO_FORMAT_PCM_I16; }
[[gnu::noinline]] NativeAudio::Format typed_format_factory() noexcept { return NativeAudio::Format::signed_i16(); }
