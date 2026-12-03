#pragma once

#include <backend/ndk/media/audio.hpp>

namespace testing::audio {
struct Provider final {
    using Audio = backend::ndk::media::Audio;
};
static_assert(backend::contracts::media::Audio::Provider<Provider>);
} // namespace testing::audio

namespace backend { using DefaultBackend = testing::audio::Provider; }
