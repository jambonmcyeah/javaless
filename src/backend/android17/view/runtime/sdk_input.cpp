#include "backend/android17/view/runtime/sdk_input.hpp"

namespace backend::android17::view::detail {

std::optional<sdk::view::InputEvent> to_sdk_input(const InputChannel::Event& event) noexcept {
    using namespace sdk::view;
    if (event.kind == InputChannel::Kind::key()) {
        if (event.action != 0 && event.action != 1) {
            return std::nullopt;
        }
        return KeyEvent{event.action == 0 ? KeyAction::down() : KeyAction::up(),
                        event.key_code, event.repeat_count, event.flags, event.event_time_ns,
                        (event.flags & 0x20) != 0};
    }
    if (event.kind == InputChannel::Kind::motion()) {
        MotionAction action = MotionAction::cancel();
        switch (event.action & 0xff) {
            case 0: action = MotionAction::down(); break;
            case 1: action = MotionAction::up(); break;
            case 2: action = MotionAction::move(); break;
            case 3: action = MotionAction::cancel(); break;
            case 5: action = MotionAction::pointer_down(); break;
            case 6: action = MotionAction::pointer_up(); break;
            case 7:
            case 9:
            case 10: action = MotionAction::hover(); break;
            // Scroll/button events need a richer public input contract.
            default: return std::nullopt;
        }
        return MotionEvent{action, event.x, event.y,
                           static_cast<std::int32_t>(event.pointer_count), event.event_time_ns};
    }
    if (event.kind == InputChannel::Kind::focus()) return FocusEvent{event.enabled};
    if (event.kind == InputChannel::Kind::touch_mode()) return TouchModeEvent{event.enabled};
    if (event.kind == InputChannel::Kind::capture()) return CaptureEvent{event.enabled};
    if (event.kind == InputChannel::Kind::drag()) return DragEvent{event.x, event.y, event.enabled};
    return std::nullopt;
}

const char* input_event_name(InputChannel::Kind kind) noexcept {
    if (kind == InputChannel::Kind::key()) return "key";
    if (kind == InputChannel::Kind::motion()) return "motion";
    if (kind == InputChannel::Kind::focus()) return "focus";
    if (kind == InputChannel::Kind::capture()) return "capture";
    if (kind == InputChannel::Kind::drag()) return "drag";
    if (kind == InputChannel::Kind::touch_mode()) return "touch_mode";
    return "unknown";
}

} // namespace backend::android17::view::detail
