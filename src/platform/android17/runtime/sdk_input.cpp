#include "runtime/sdk_input.h"

namespace execapp {
namespace {

[[nodiscard]] std::optional<jl::view::KeyAction> key_action(std::int32_t value) noexcept {
    using jl::view::KeyAction;
    switch (value) {
        case 0: return KeyAction::down();
        case 1: return KeyAction::up();
        case 2: return KeyAction::multiple();
        default: return std::nullopt;
    }
}

[[nodiscard]] std::optional<jl::view::MotionAction> motion_action(std::int32_t value) noexcept {
    using jl::view::MotionAction;
    switch (value & 0xff) {
        case 0: return MotionAction::down();
        case 1: return MotionAction::up();
        case 2: return MotionAction::move();
        case 3: return MotionAction::cancel();
        case 4: return MotionAction::outside();
        case 5: return MotionAction::pointer_down();
        case 6: return MotionAction::pointer_up();
        case 7: return MotionAction::hover_move();
        case 8: return MotionAction::scroll();
        case 9: return MotionAction::hover_enter();
        case 10: return MotionAction::hover_exit();
        case 11: return MotionAction::button_press();
        case 12: return MotionAction::button_release();
        default: return std::nullopt;
    }
}

} // namespace

std::optional<jl::view::InputEvent> to_sdk_input(const InputEvent& event) noexcept {
    using namespace jl::view;
    switch (event.kind) {
        case InputEventKind::Key: {
            const auto action = key_action(event.action);
            if (!action) return std::nullopt;
            return KeyEvent{
                .action = *action,
                .key_code = event.key_code,
                .repeat_count = event.repeat_count,
                .flags = event.flags,
                .event_time_ns = event.event_time_ns,
                .down_time_ns = event.down_time_ns,
                .event_id = event.event_id,
                .device_id = event.device_id,
                .display_id = event.display_id,
                .source = event.source,
                .scan_code = event.scan_code,
                .meta_state = event.meta_state,
            };
        }
        case InputEventKind::Motion: {
            const auto action = motion_action(event.action);
            if (!action || event.pointer_count == 0 || event.pointer_count > max_motion_pointers) {
                return std::nullopt;
            }
            if ((*action == MotionAction::pointer_down() || *action == MotionAction::pointer_up()) &&
                event.action_index >= event.pointer_count) return std::nullopt;
            MotionEvent result{
                .action = *action,
                .x = event.pointers[0].coordinates.x,
                .y = event.pointers[0].coordinates.y,
                .pointer_count = event.pointer_count,
                .event_time_ns = event.event_time_ns,
                .down_time_ns = event.down_time_ns,
                .event_id = event.event_id,
                .device_id = event.device_id,
                .display_id = event.display_id,
                .source = event.source,
                .flags = event.flags,
                .meta_state = event.meta_state,
                .button_state = event.button_state,
                .action_button = event.action_button,
                .edge_flags = event.edge_flags,
                .classification = event.classification,
                .action_index = event.action_index,
                .x_precision = event.x_precision,
                .y_precision = event.y_precision,
                .cursor_position = event.cursor_position,
            };
            for (std::size_t index = 0; index < event.pointer_count; ++index) {
                result.pointer_data[index] = event.pointers[index];
            }
            return result;
        }
        case InputEventKind::Focus: return FocusEvent{event.enabled};
        case InputEventKind::TouchMode: return TouchModeEvent{event.enabled};
        case InputEventKind::Capture: return CaptureEvent{event.enabled};
        case InputEventKind::Drag: return DragEvent{event.x, event.y, event.enabled};
    }
    return std::nullopt;
}

} // namespace execapp
