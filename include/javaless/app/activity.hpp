#pragma once

#include <javaless/content/context.hpp>
#include <javaless/graphics/canvas.hpp>
#include <javaless/view/input_event.hpp>

#include <memory>

namespace javaless::app {

// All callbacks run serially on the platform's application thread. Canvas and
// input references are valid only until their callbacks return. Returning an
// error leaves the failed lifecycle transition incomplete; the backend must
// report it rather than acknowledging successful work to the system.
class Activity {
public:
    virtual ~Activity() noexcept = default;
    [[nodiscard]] virtual Status on_create(ref<content::Context>) noexcept { return {}; }
    [[nodiscard]] virtual Status on_start() noexcept { return {}; }
    [[nodiscard]] virtual Status on_resume() noexcept { return {}; }
    [[nodiscard]] virtual Status on_pause() noexcept { return {}; }
    [[nodiscard]] virtual Status on_stop() noexcept { return {}; }
    [[nodiscard]] virtual Status on_destroy() noexcept { return {}; }
    [[nodiscard]] virtual Status on_draw(ref<graphics::Canvas>) noexcept { return {}; }
    [[nodiscard]] virtual Result<bool> on_input(ref<const view::InputEvent>) noexcept { return false; }
    [[nodiscard]] virtual Result<bool> on_back() noexcept { return false; }
};

// Platform entry point for an app linked with exactly one backend. Takes
// ownership of the activity and returns a process exit status.
[[nodiscard]] int run(int argc, char** argv, std::unique_ptr<Activity> activity) noexcept;

} // namespace javaless::app
