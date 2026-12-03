#include <sdk/os/looper.hpp>

#include <atomic>
#include <expected>
#include <optional>
#include <variant>

namespace examples {

// Call on the Looper's thread after registering descriptors. The stopping thread
// first publishes stop=true, then wakes a retained Looper. Its owner must survive
// until this loop exits. Event processing runs here, outside the native poll.
[[nodiscard]] std::expected<void, backend::DefaultBackend::Looper::Error> poll_events(
        sdk::os::Looper<> looper, const std::atomic_bool& stop,
        void (*on_event)(const backend::DefaultBackend::Looper::DescriptorEvent&) noexcept) noexcept {
    if (!on_event) {
        return std::unexpected(backend::DefaultBackend::Looper::Error{
            backend::DefaultBackend::Looper::Status::invalid_argument(), std::nullopt});
    }
    while (!stop.load(std::memory_order_acquire)) {
        auto result = looper.poll_once();
        // A ready descriptor, timeout, callback, or failure can also consume a
        // wake. Never wait for a dedicated Wake outcome before observing stop.
        if (stop.load(std::memory_order_acquire)) return {};
        if (!result) return std::unexpected(result.error());
        if (const auto* event = std::get_if<backend::DefaultBackend::Looper::DescriptorEvent>(&*result)) {
            on_event(*event);
        }
    }
    return {};
}

} // namespace examples
