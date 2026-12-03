#pragma once

#include <javaless/core/owned.hpp>
#include <javaless/core/semantic.hpp>

#include <concepts>
#include <string_view>

namespace jl::backend {

template<class DomainTag>
struct ContextTypes {
    using Domain = DomainTag;
    using ErrorCode = semantic::ErrorCode<Domain>;
    using Error = semantic::Error<Domain>;
    template<class T>
    using Result = semantic::Result<Domain, T>;
    using Status = semantic::Status<Domain>;
    using Extent = semantic::Extent<Domain>;
    using Capability = semantic::Capability<Domain>;
    using Capabilities = semantic::Capabilities<Domain>;
};

// Component objects are cheap reference views. A const view may perform an
// operation on its referenced resource; copying the view never acquires it.
template<class View>
concept Window = Reference<View> && requires(const View& window) {
    typename View::Domain;
    requires (!semantic::is_frontend_domain<typename View::Domain>);
    { window.extent() } noexcept ->
        std::same_as<semantic::Extent<typename View::Domain>>;
    { window.redraw() } noexcept ->
        std::same_as<semantic::Status<typename View::Domain>>;
};

template<class View>
concept Context = Reference<View> && requires(const View& context) {
    typename View::Domain;
    typename View::Window;
    requires Window<typename View::Window>;
    requires std::same_as<typename View::Domain, typename View::Window::Domain>;
    { context.window() } noexcept -> std::same_as<typename View::Window>;
    { context.finish() } noexcept ->
        std::same_as<semantic::Status<typename View::Domain>>;
    { context.package_name() } noexcept -> std::same_as<std::string_view>;
    { context.capabilities() } noexcept ->
        std::same_as<semantic::Capabilities<typename View::Domain>>;
};

template<class Provider>
concept ContextProvider = requires {
    typename Provider::Context;
    requires Context<typename Provider::Context>;
};

} // namespace jl::backend
