#pragma once

#include <backend/contracts/graphics/extent.hpp>
#include <backend/contracts/value_types.hpp>
#include <core/owned.hpp>

#include <concepts>
#include <expected>

namespace backend::contracts::view {

// A const view may operate on its referenced resource. Ordinary view copies
// preserve identity and do not acquire or release the resource.
template<class View>
concept Window = core::Reference<View> && requires(const View& window) {
    typename View::Error;
    requires Error<typename View::Error>;
    typename View::Extent;
    requires graphics::Extent<typename View::Extent>;
    { window.extent() } noexcept -> std::same_as<typename View::Extent>;
    { window.redraw() } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
};

} // namespace backend::contracts::view
