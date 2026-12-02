#include "integration/android17/sdk_input.h"

namespace execapp {

std::optional<javaless::view::InputEvent<>> to_sdk_input(javaless::ref<const InputEvent> event) noexcept {
    using namespace javaless::view;
    switch (event->kind) {
        case InputEventKind::Key:
            if (event->action != 0 && event->action != 1) {
                return std::nullopt;
            }
            return KeyEvent<>{event->action == 0 ? KeyAction<>::down : KeyAction<>::up,
                            event->key_code, event->repeat_count, event->flags, event->event_time_ns};
        case InputEventKind::Motion: {
            MotionAction<> action;
            switch (event->action & 0xff) {
                case 0: action = MotionAction<>::down; break;
                case 1: action = MotionAction<>::up; break;
                case 2: action = MotionAction<>::move; break;
                case 3: action = MotionAction<>::cancel; break;
                case 5: action = MotionAction<>::pointer_down; break;
                case 6: action = MotionAction<>::pointer_up; break;
                case 7:
                case 9:
                case 10: action = MotionAction<>::hover; break;
                // Scroll/button events need a richer public input contract.
                default: return std::nullopt;
            }
            return MotionEvent<>{action, event->x, event->y,
                               static_cast<std::int32_t>(event->pointer_count), event->event_time_ns};
        }
        case InputEventKind::Focus: return FocusEvent<>{event->enabled};
        case InputEventKind::TouchMode: return TouchModeEvent<>{event->enabled};
        case InputEventKind::Capture: return CaptureEvent<>{event->enabled};
        case InputEventKind::Drag: return DragEvent<>{event->x, event->y, event->enabled};
    }
    return std::nullopt;
}

} // namespace execapp
