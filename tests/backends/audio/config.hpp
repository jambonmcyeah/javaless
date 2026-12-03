#pragma once

#include <javaless/backend/ndk/audio/audio.hpp>

namespace jl::testing::audio {
struct Provider final {
    using Audio = backend::ndk::Audio;
};
static_assert(backend::media::AudioProvider<Provider>);
} // namespace jl::testing::audio

namespace jl { using DefaultBackend = testing::audio::Provider; }
