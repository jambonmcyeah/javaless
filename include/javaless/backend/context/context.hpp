#pragma once

#include <javaless/backend/value_types.hpp>
#include <javaless/core/owned.hpp>
#include <javaless/core/semantic.hpp>

#include <concepts>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <string_view>

namespace jl::backend {

// A const view may operate on its referenced resource. Ordinary view copies
// preserve identity and do not acquire or release the resource.
template<class View>
concept Window = Reference<View> && requires(const View& window) {
    typename View::Error;
    requires Error<typename View::Error>;
    typename View::Extent;
    requires Extent<typename View::Extent>;
    { window.extent() } noexcept -> std::same_as<typename View::Extent>;
    { window.redraw() } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
};

template<class View>
concept Context = Reference<View> && requires(const View& context) {
    typename View::Error;
    requires Error<typename View::Error>;
    typename View::Window;
    typename View::Capabilities;
    requires Window<typename View::Window>;
    requires std::same_as<typename View::Error, typename View::Window::Error>;
    requires Capabilities<typename View::Capabilities>;
    { context.window() } noexcept -> std::same_as<typename View::Window>;
    { context.finish() } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
    { context.package_name() } noexcept -> std::same_as<std::string_view>;
    { context.capabilities() } noexcept -> std::same_as<typename View::Capabilities>;
};

template<class Provider>
concept ContextProvider = requires {
    typename Provider::Context;
    requires Context<typename Provider::Context>;
};

} // namespace jl::backend
