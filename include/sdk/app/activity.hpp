#pragma once

#include <sdk/content/context.hpp>
#include <sdk/graphics/canvas.hpp>
#include <sdk/view/input_event.hpp>

#include <memory>

namespace sdk::app {

// All callbacks run serially on the platform's application thread. Canvas and
// input references are valid only until their callbacks return. Returning an
// error leaves the failed lifecycle transition incomplete; the backend must
// report it rather than acknowledging successful work to the system. Callbacks
// return recoverable failures through expected. They must not throw; unexpected
// dependency exceptions terminate at the nonthrowing callback boundary.
class Activity {
public:
    virtual ~Activity() noexcept = default;
    [[nodiscard]] virtual core::Status on_create(content::Context&) noexcept { return {}; }
    [[nodiscard]] virtual core::Status on_start() noexcept { return {}; }
    [[nodiscard]] virtual core::Status on_resume() noexcept { return {}; }
    [[nodiscard]] virtual core::Status on_pause() noexcept { return {}; }
    [[nodiscard]] virtual core::Status on_stop() noexcept { return {}; }
    [[nodiscard]] virtual core::Status on_destroy() noexcept { return {}; }
    [[nodiscard]] virtual core::Status on_draw(graphics::Canvas&) noexcept { return {}; }
    [[nodiscard]] virtual core::Result<bool> on_input(const view::InputEvent&) noexcept { return false; }
    [[nodiscard]] virtual core::Result<bool> on_back() noexcept { return false; }
};

// Platform entry point for an app linked with exactly one backend. Takes
// ownership of the activity and returns a process exit status.
[[nodiscard]] int run(int argc, char** argv, std::unique_ptr<Activity> activity);

} // namespace sdk::app
