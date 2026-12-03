#pragma once

#include <backend/contracts/value_types.hpp>

#include <concepts>

namespace backend::contracts::os {

template<class Code>
concept Capability = ClosedCode<Code> && requires {
    { Code::activity_lifecycle() } noexcept -> std::same_as<Code>;
    { Code::software_window() } noexcept -> std::same_as<Code>;
    { Code::native_window() } noexcept -> std::same_as<Code>;
    { Code::opengl_es() } noexcept -> std::same_as<Code>;
    { Code::vulkan() } noexcept -> std::same_as<Code>;
    { Code::primary_pointer() } noexcept -> std::same_as<Code>;
    { Code::keyboard() } noexcept -> std::same_as<Code>;
    { Code::text_input() } noexcept -> std::same_as<Code>;
    { Code::mouse() } noexcept -> std::same_as<Code>;
    { Code::gamepad() } noexcept -> std::same_as<Code>;
    { Code::haptics() } noexcept -> std::same_as<Code>;
    { Code::audio_playback() } noexcept -> std::same_as<Code>;
    { Code::audio_capture() } noexcept -> std::same_as<Code>;
    { Code::sensors() } noexcept -> std::same_as<Code>;
    { Code::camera() } noexcept -> std::same_as<Code>;
    { Code::clipboard() } noexcept -> std::same_as<Code>;
    { Code::file_dialogs() } noexcept -> std::same_as<Code>;
    { Code::permissions() } noexcept -> std::same_as<Code>;
};

template<class Value>
concept Capabilities = requires(Value& value, const Value& constant,
                                typename Value::Capability capability) {
    requires Capability<typename Value::Capability>;
    { constant.supports(capability) } noexcept -> std::same_as<bool>;
    { value.set(capability, true) } noexcept -> std::same_as<void>;
};

} // namespace backend::contracts::os
