// Compile with Clang -O2 -S against actual NDK headers; compare view ABI.
// Public control/I/O methods add checked frontend policy to raw native calls.
#include <javaless/media/audio.hpp>

using NativeBuilder = jl::backend::ndk::Audio::StreamBuilder;
using NativeStream = jl::backend::ndk::Audio::Stream;
using Audio = jl::media::Audio<>;
using FrontBuilder = Audio::StreamBuilder;
using FrontStream = Audio::Stream;

static_assert(sizeof(NativeBuilder) == sizeof(void*));
static_assert(sizeof(NativeStream) == sizeof(void*));
static_assert(sizeof(FrontBuilder) == sizeof(void*));
static_assert(sizeof(FrontStream) == sizeof(void*));
static_assert(sizeof(jl::owned<FrontStream>) == sizeof(void*));

[[gnu::noinline]] NativeBuilder native_builder_identity(NativeBuilder value) noexcept { return value; }
[[gnu::noinline]] FrontBuilder frontend_builder_identity(FrontBuilder value) noexcept { return value; }
[[gnu::noinline]] NativeStream native_stream_identity(NativeStream value) noexcept { return value; }
[[gnu::noinline]] FrontStream frontend_stream_identity(FrontStream value) noexcept { return value; }
[[gnu::noinline]] bool native_stream_valid(NativeStream value) noexcept { return value.valid(); }
[[gnu::noinline]] bool frontend_stream_valid(FrontStream value) noexcept { return value.valid(); }
