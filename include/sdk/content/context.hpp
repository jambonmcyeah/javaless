#pragma once

#include <core/result.hpp>
#include <sdk/os/capabilities.hpp>
#include <sdk/view/window.hpp>

#include <string_view>

namespace sdk::content {

// Owned by the platform for the activity session. References and string views
// returned here are borrowed and must not outlive the session.
class Context {
public:
    virtual ~Context() = default;
    [[nodiscard]] virtual view::Window& window() = 0;
    [[nodiscard]] virtual core::Status finish() = 0;
    [[nodiscard]] virtual std::string_view package_name() const noexcept = 0;
    [[nodiscard]] virtual const os::Capabilities& capabilities() const noexcept = 0;
};

} // namespace sdk::content
