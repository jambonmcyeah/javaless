#pragma once

#include <javaless/core/build.hpp>

#include <array>
#include <cstddef>
#include <initializer_list>

namespace javaless::os {

enum class Capability {
    activity_lifecycle,
    software_window,
    native_window,
    opengl_es,
    vulkan,
    primary_pointer,
    keyboard,
    text_input,
    mouse,
    gamepad,
    haptics,
    audio_playback,
    audio_capture,
    sensors,
    camera,
    clipboard,
    file_dialogs,
    permissions,
    count,
};

// Describes implemented backend functionality. Permission, device presence,
// and individual operation failures still require separate handling.
class Capabilities {
public:
    constexpr Capabilities() noexcept = default;
    constexpr Capabilities(std::initializer_list<Capability> supported) noexcept {
        for (const auto capability : supported) {
            set(capability);
        }
    }

    [[nodiscard]] constexpr bool supports(Capability capability) const noexcept {
        const auto index = static_cast<std::size_t>(capability);
        return index < values_.size() && values_[index];
    }

    constexpr void set(Capability capability, bool supported = true) noexcept {
        const auto index = static_cast<std::size_t>(capability);
        if (index < values_.size()) {
            values_[index] = supported;
        }
    }

private:
    std::array<bool, static_cast<std::size_t>(Capability::count)> values_{};
};

} // namespace javaless::os
