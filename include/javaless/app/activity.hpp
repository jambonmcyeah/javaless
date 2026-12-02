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
    virtual ~Activity() = default;
    [[nodiscard]] virtual Status on_create(content::Context&) { return {}; }
    [[nodiscard]] virtual Status on_start() { return {}; }
    [[nodiscard]] virtual Status on_resume() { return {}; }
    [[nodiscard]] virtual Status on_pause() { return {}; }
    [[nodiscard]] virtual Status on_stop() { return {}; }
    [[nodiscard]] virtual Status on_destroy() { return {}; }
    [[nodiscard]] virtual Status on_draw(graphics::Canvas&) { return {}; }
    [[nodiscard]] virtual Result<bool> on_input(const view::InputEvent&) { return false; }
    [[nodiscard]] virtual Result<bool> on_back() { return false; }
};

// Platform entry point for an app linked with exactly one backend. Takes
// ownership of the activity and returns a process exit status.
[[nodiscard]] int run(int argc, char** argv, std::unique_ptr<Activity> activity);

} // namespace javaless::app
