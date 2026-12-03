#include <javaless/media/audio.hpp>

// The application selects its provider with JAVALESS_BACKEND_CONFIG, keeps the
// returned owner alive, and serializes its stream/control thread with cleanup.
std::expected<jl::owned<jl::media::AudioStream<>>, jl::media::AudioError<>>
open_game_output() noexcept {
    using Builder = jl::media::AudioStreamBuilder<>;
    auto builder = Builder::create();
    if (!builder) return std::unexpected(builder.error());
    Builder::Configuration configuration;
    configuration.format = Builder::Configuration::Format::signed_i16();
    configuration.channel_count = 2;
    configuration.performance_mode = Builder::Configuration::PerformanceMode::low_latency();
    configuration.usage = Builder::Configuration::Usage::game();
    auto configured = (*builder)->configure(configuration);
    if (!configured) return std::unexpected(configured.error());
    // Use the returned stream's actual sample rate/device/buffer properties.
    return (*builder)->open();
}
