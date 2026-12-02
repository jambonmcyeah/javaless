#pragma once

#include <javaless/content/context.hpp>
#include <javaless/graphics/canvas.hpp>
#include <javaless/view/input_event.hpp>

#include <memory>

namespace javaless::app {

// Application callbacks are virtual application policy, not backend dispatch.
// All callbacks run serially on the application's thread. Canvas/input borrows
// are valid until the callback returns. A failed callback leaves that lifecycle
// step incomplete and must be reported instead of acknowledged as successful.
template<backend::ContextBackend T = Backend>
class Activity {
public:
    virtual ~Activity() noexcept = default;
    [[nodiscard]] virtual Status<T> on_create(ref<content::Context<T>>) noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_start() noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_resume() noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_pause() noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_stop() noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_destroy() noexcept { return {}; }
    [[nodiscard]] virtual Status<T> on_draw(ref<graphics::Canvas<T>>) noexcept { return {}; }
    [[nodiscard]] virtual Result<bool, Error<T>> on_input(ref<const view::InputEvent<T>>) noexcept {
        return false;
    }
    [[nodiscard]] virtual Result<bool, Error<T>> on_back() noexcept { return false; }
};

// The executable supplies exactly one entry implementation for Backend.
[[nodiscard]] int run(int argc, char** argv, std::unique_ptr<Activity<>> activity) noexcept;

} // namespace javaless::app
