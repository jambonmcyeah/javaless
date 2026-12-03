#pragma once

#include <sdk/app/activity_session.hpp>

#include <utility>
#include <variant>

namespace sdk::view {

// ActivitySession owns lifecycle/re-entry validation. These portable application
// policies return the exact callback/service errors, without transport mapping.
[[nodiscard, clang::always_inline]] inline core::Result<bool> dispatch_back(
        app::ActivitySession& session, content::Context& context) noexcept {
    if (session.state() != app::ActivityState::resumed()) return false;
    auto handled = session.back();
    if (!handled) return std::unexpected(std::move(handled.error()));
    if (!*handled) {
        auto finished = context.finish();
        if (!finished) return std::unexpected(std::move(finished.error()));
    }
    return true;
}

[[nodiscard, clang::always_inline]] inline core::Result<bool> dispatch_input(
        app::ActivitySession& session, content::Context& context, const InputEvent& event) noexcept {
    if (session.state() != app::ActivityState::resumed()) return false;
    auto handled = session.input(event);
    if (!handled || *handled) return handled;
    // Key codes use Android's public semantic IDs; private action/flag wire
    // translation has already supplied the closed action and canceled value.
    const auto* key = std::get_if<KeyEvent>(&event);
    if (key && key->key_code == 4 && key->action == KeyAction::up() && !key->canceled) {
        return dispatch_back(session, context);
    }
    return false;
}

} // namespace sdk::view
