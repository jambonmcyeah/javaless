#pragma once

#include <javaless/core/ref.hpp>
#include <javaless/core/result.hpp>
#include <javaless/os/capabilities.hpp>
#include <javaless/view/window.hpp>

#include <string_view>

namespace javaless::content {

// Owned by the platform for the activity session. References and string views
// returned here are borrowed and must not outlive the session.
class Context {
public:
    virtual ~Context() noexcept = default;
    [[nodiscard]] virtual ref<view::Window> window() noexcept = 0;
    [[nodiscard]] virtual Status finish() noexcept = 0;
    [[nodiscard]] virtual std::string_view package_name() const noexcept = 0;
    [[nodiscard]] virtual ref<const os::Capabilities> capabilities() const noexcept = 0;
};

} // namespace javaless::content
