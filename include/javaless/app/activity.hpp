#pragma once

#include <javaless/content/context.hpp>
#include <javaless/graphics/rgba_frame.hpp>
#include <javaless/view/input_event.hpp>

#include <expected>
#include <memory>
#include <utility>

namespace jl::app {

// Application callbacks run serially on the application thread. The callback
// interface is polymorphic; Context and Window operations are statically bound
// to T. Frame bytes and input references expire when their callbacks return.
template<backend::Backend T = DefaultBackend>
    requires backend::ContextProvider<T>
class Activity {
public:
    using Provider = T;
    using Error = typename content::Context<T>::Error;
    template<class Value> using Result = std::expected<Value, Error>;
    using Status = Result<void>;

    virtual ~Activity() noexcept = default;
    [[nodiscard]] virtual Status on_create(content::Context<T>) noexcept { return {}; }
    [[nodiscard]] virtual Status on_start() noexcept { return {}; }
    [[nodiscard]] virtual Status on_resume() noexcept { return {}; }
    [[nodiscard]] virtual Status on_pause() noexcept { return {}; }
    [[nodiscard]] virtual Status on_stop() noexcept { return {}; }
    [[nodiscard]] virtual Status on_destroy() noexcept { return {}; }
    [[nodiscard]] virtual Status on_draw(graphics::RgbaFrame<T>) noexcept { return {}; }
    [[nodiscard]] virtual Result<bool> on_input(const view::InputEvent&) noexcept { return false; }
    [[nodiscard]] virtual Result<bool> on_back() noexcept { return false; }
};

// The selected platform integration supplies run<DefaultBackend>. This takes
// ownership of the application callback object, not of its borrowed Context.
template<backend::Backend T = DefaultBackend>
    requires backend::ContextProvider<T>
[[nodiscard]] int run(int argc, char** argv, std::unique_ptr<Activity<T>> activity) noexcept;

// Preserve the derived application type at the call site, then transfer its
// ownership through the chosen callback interface at the platform boundary.
template<class Application>
    requires requires { typename Application::Provider; } &&
        backend::ContextProvider<typename Application::Provider> &&
        std::derived_from<Application, Activity<typename Application::Provider>> &&
        (!std::same_as<Application, Activity<typename Application::Provider>>)
[[nodiscard]] int run(int argc, char** argv, std::unique_ptr<Application> activity) noexcept {
    using Provider = typename Application::Provider;
    return run<Provider>(argc, argv, std::unique_ptr<Activity<Provider>>{std::move(activity)});
}

} // namespace jl::app
