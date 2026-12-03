#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/content/context.hpp>
#include <javaless/graphics/extent.hpp>
#include <javaless/view/input_event.hpp>

#include <cstddef>
#include <memory>
#include <span>

namespace jl::app {

// Application callbacks are virtual application policy, not backend dispatch.
// All callbacks run serially on the application's thread. Pixel/input borrows
// are valid until the callback returns. A failed callback leaves that lifecycle
// step incomplete and must be reported instead of acknowledged as successful.
template<backend::Backend T = DefaultBackend>
    requires backend::Context<T>
class Activity {
public:
    virtual ~Activity() noexcept = default;
    [[nodiscard]] virtual Status<T> on_create(ref<content::Context<T>>) noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_start() noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_resume() noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_pause() noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_stop() noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_destroy() noexcept { return {}; }
    // The current software-window path supplies writable RGBA8888 bytes. The
    // caller keeps the mapping valid and supplies its actual extent/row stride.
    // The callback must not retain the pixels after returning.
    [[nodiscard]] virtual Status<T> on_draw(
        std::span<std::byte>, graphics::Extent<T>, std::size_t) noexcept { return {}; }
    [[nodiscard]] virtual Result<bool, Error<T>> on_input(ref<const view::InputEvent<T>>) noexcept {
        return false;
    }
    [[nodiscard]] virtual Result<bool, Error<T>> on_back() noexcept { return false; }
};

// The executable supplies exactly one entry implementation for DefaultBackend.
[[nodiscard]] int run(int argc, char** argv, std::unique_ptr<Activity<>> activity) noexcept;

} // namespace jl::app
