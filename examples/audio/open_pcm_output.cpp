#include <sdk/media/audio.hpp>

// The application selects its provider with JAVALESS_BACKEND_CONFIG, keeps the
// returned owner alive, and serializes its stream/control thread with cleanup.
std::expected<core::owned<sdk::media::Audio<>::Stream>, sdk::media::Audio<>::Error>
open_game_output() noexcept {
    using Audio = sdk::media::Audio<>;
    using Values = backend::DefaultBackend::Audio;
    auto builder = Audio::StreamBuilder::create();
    if (!builder) return std::unexpected(builder.error());
    Audio::Configuration configuration;
    configuration.format = Values::Format::signed_i16();
    configuration.channel_count = 2;
    configuration.performance_mode = Values::PerformanceMode::low_latency();
    configuration.usage = Values::Usage::game();
    auto configured = (*builder)->configure(configuration);
    if (!configured) return std::unexpected(configured.error());
    // Use the returned stream's actual sample rate/device/buffer properties.
    return (*builder)->open();
}
