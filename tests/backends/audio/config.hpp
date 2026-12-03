#pragma once

#include <javaless/backend/ndk/media/audio.hpp>

namespace jl::testing::audio {
struct Provider final {
    using Audio = backend::ndk::Audio;
};
static_assert(backend::media::Audio::Provider<Provider>);
} // namespace jl::testing::audio

namespace jl { using DefaultBackend = testing::audio::Provider; }
