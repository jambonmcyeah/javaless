#include "backend/android17/view/runtime/sdk_input.hpp"

#include <sdk/app/activity_session.hpp>

#include <string>
#include <string_view>

namespace backend::android17::view::detail {
namespace {

[[nodiscard]] std::unexpected<InputError> callback_failure(std::string_view operation,
    const core::Error& error) noexcept {
    return std::unexpected(InputError{InputErrorCode::callback_failure(), error.native_code,
                                     std::string(operation) + ": " + error.message});
}

} // namespace

std::optional<sdk::view::InputEvent> to_sdk_input(const InputEvent& event) noexcept {
    using namespace sdk::view;
    switch (event.kind) {
        case InputEventKind::Key:
            if (event.action != 0 && event.action != 1) {
                return std::nullopt;
            }
            return KeyEvent{event.action == 0 ? KeyAction::down : KeyAction::up,
                            event.key_code, event.repeat_count, event.flags, event.event_time_ns};
        case InputEventKind::Motion: {
            MotionAction action;
            switch (event.action & 0xff) {
                case 0: action = MotionAction::down; break;
                case 1: action = MotionAction::up; break;
                case 2: action = MotionAction::move; break;
                case 3: action = MotionAction::cancel; break;
                case 5: action = MotionAction::pointer_down; break;
                case 6: action = MotionAction::pointer_up; break;
                case 7:
                case 9:
                case 10: action = MotionAction::hover; break;
                // Scroll/button events need a richer public input contract.
                default: return std::nullopt;
            }
            return MotionEvent{action, event.x, event.y,
                               static_cast<std::int32_t>(event.pointer_count), event.event_time_ns};
        }
        case InputEventKind::Focus: return FocusEvent{event.enabled};
        case InputEventKind::TouchMode: return TouchModeEvent{event.enabled};
        case InputEventKind::Capture: return CaptureEvent{event.enabled};
        case InputEventKind::Drag: return DragEvent{event.x, event.y, event.enabled};
    }
    return std::nullopt;
}

InputResult<bool> dispatch_sdk_input(sdk::app::ActivitySession& session,
    const sdk::view::InputEvent& event) noexcept {
    auto result = session.input(event);
    if (!result) return callback_failure("application input", result.error());
    return *result;
}

InputResult<bool> dispatch_sdk_back(sdk::app::ActivitySession& session,
    sdk::content::Context& context) noexcept {
    auto handled = session.back();
    if (!handled) return callback_failure("application back", handled.error());
    if (!*handled) {
        auto finished = context.finish();
        if (!finished) return callback_failure("activity finish", finished.error());
    }
    return true;
}

} // namespace backend::android17::view::detail
