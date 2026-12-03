#pragma once

#include <sdk/content/context.hpp>
#include <sdk/graphics/rgba_frame.hpp>
#include <sdk/view/input_event.hpp>

#include <memory>

namespace sdk::app {

// All callbacks run serially on the platform's application thread. Frame and
// input references are valid only until their callbacks return. Returning an
// error leaves the failed lifecycle transition incomplete; the backend must
// report it rather than acknowledging successful work to the system.
class Activity {
public:
    virtual ~Activity() = default;
    [[nodiscard]] virtual core::Status on_create(content::Context&) { return {}; }
    [[nodiscard]] virtual core::Status on_start() { return {}; }
    [[nodiscard]] virtual core::Status on_resume() { return {}; }
    [[nodiscard]] virtual core::Status on_pause() { return {}; }
    [[nodiscard]] virtual core::Status on_stop() { return {}; }
    [[nodiscard]] virtual core::Status on_destroy() { return {}; }
    [[nodiscard]] virtual core::Status on_draw(graphics::RgbaFrame) noexcept { return {}; }
    // Input and Back callbacks return ordinary failures through expected. They
    // must not throw across the transport's nonthrowing callback boundary.
    [[nodiscard]] virtual core::Result<bool> on_input(const view::InputEvent&) noexcept { return false; }
    [[nodiscard]] virtual core::Result<bool> on_back() noexcept { return false; }
};

// Platform entry point for an app linked with exactly one backend. Takes
// ownership of the activity and returns a process exit status.
[[nodiscard]] int run(int argc, char** argv, std::unique_ptr<Activity> activity);

} // namespace sdk::app
