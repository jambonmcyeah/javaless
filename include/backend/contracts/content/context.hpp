#pragma once

#include <backend/contracts/os/capabilities.hpp>
#include <backend/contracts/view/window.hpp>

#include <concepts>
#include <expected>
#include <string_view>

namespace backend::contracts::content {

template<class View>
concept Context = core::Reference<View> && requires(const View& context) {
    typename View::Error;
    requires Error<typename View::Error>;
    typename View::Window;
    typename View::Capabilities;
    requires view::Window<typename View::Window>;
    requires std::same_as<typename View::Error, typename View::Window::Error>;
    requires os::Capabilities<typename View::Capabilities>;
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

} // namespace backend::contracts::content
