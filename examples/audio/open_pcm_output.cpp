#include <javaless/media/audio.hpp>

// The application selects its provider with JAVALESS_BACKEND_CONFIG, keeps the
// returned owner alive, and serializes its stream/control thread with cleanup.
std::expected<jl::owned<jl::media::Audio<>::Stream>, jl::media::Audio<>::Error>
open_game_output() noexcept {
    using Audio = jl::media::Audio<>;
    auto builder = Audio::StreamBuilder::create();
    if (!builder) return std::unexpected(builder.error());
    Audio::Configuration configuration;
    configuration.format = Audio::Format::signed_i16();
    configuration.channel_count = 2;
    configuration.performance_mode = Audio::PerformanceMode::low_latency();
    configuration.usage = Audio::Usage::game();
    auto configured = (*builder)->configure(configuration);
    if (!configured) return std::unexpected(configured.error());
    // Use the returned stream's actual sample rate/device/buffer properties.
    return (*builder)->open();
}
