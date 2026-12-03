#include "runtime/sdk_input.h"

#include <javaless/backend/value_types.hpp>

#include <array>
#include <cstdio>
#include <type_traits>
#include <variant>

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

static_assert(jl::backend::ClosedCode<jl::view::KeyAction>);
static_assert(jl::backend::ClosedCode<jl::view::MotionAction>);
static_assert(jl::backend::ClosedCode<jl::view::ToolType>);
static_assert(std::is_trivially_copyable_v<jl::view::MotionEvent>);
static_assert(noexcept(execapp::to_sdk_input(execapp::InputEvent{})));

void key_fields() noexcept {
    execapp::InputEvent raw;
    raw.kind = execapp::InputEventKind::Key;
    raw.action = 1;
    raw.key_code = 4;
    raw.repeat_count = 7;
    raw.flags = 0x20;
    raw.event_time_ns = 1234567890123LL;
    raw.down_time_ns = 1234567890000LL;
    raw.event_id = 23;
    raw.device_id = -1;
    raw.display_id = 4;
    raw.source = 0x101;
    raw.scan_code = 105;
    raw.meta_state = 0x1001;
    const auto converted = execapp::to_sdk_input(raw);
    check(converted.has_value(), "key event was not translated");
    if (!converted) return;
    const auto& key = std::get<jl::view::KeyEvent>(*converted);
    check(key.action == jl::view::KeyAction::up() && key.key_code == 4, "key action/code preserved");
    check(key.repeat_count == 7 && key.flags == 0x20, "key repeat/cancellation preserved");
    check(key.event_time_ns == raw.event_time_ns && key.down_time_ns == raw.down_time_ns,
          "full key timestamps preserved");
    check(key.event_id == 23 && key.device_id == -1 && key.display_id == 4, "key identities preserved");
    check(key.source == 0x101 && key.scan_code == 105 && key.meta_state == 0x1001,
          "key source/scancode/modifiers preserved");
    raw.action = 0;
    check(std::get<jl::view::KeyEvent>(*execapp::to_sdk_input(raw)).action == jl::view::KeyAction::down(),
          "key down remains distinct");
    raw.action = 2;
    check(std::get<jl::view::KeyEvent>(*execapp::to_sdk_input(raw)).action == jl::view::KeyAction::multiple(),
          "Android multiple action remains distinct without fabricating text");
    raw.action = 3;
    check(!execapp::to_sdk_input(raw), "unknown key action is unhandled");
}

void motion_actions() noexcept {
    using jl::view::MotionAction;
    const std::array cases{
        std::pair{0, MotionAction::down()}, std::pair{1, MotionAction::up()},
        std::pair{2, MotionAction::move()}, std::pair{3, MotionAction::cancel()},
        std::pair{4, MotionAction::outside()}, std::pair{0x105, MotionAction::pointer_down()},
        std::pair{0x106, MotionAction::pointer_up()}, std::pair{7, MotionAction::hover_move()},
        std::pair{8, MotionAction::scroll()}, std::pair{9, MotionAction::hover_enter()},
        std::pair{10, MotionAction::hover_exit()}, std::pair{11, MotionAction::button_press()},
        std::pair{12, MotionAction::button_release()},
    };
    execapp::InputEvent raw;
    raw.kind = execapp::InputEventKind::Motion;
    raw.pointers[0].coordinates = {12.5F, -7.0F, 1, -2, 0.5F};
    raw.pointers[0].id = 29;
    raw.pointers[1].id = 3;
    raw.pointer_count = 2;
    raw.event_time_ns = 918273645;
    for (const auto& [wire_action, public_action] : cases) {
        raw.action = wire_action;
        raw.action_index = static_cast<unsigned>(wire_action >> 8);
        const auto converted = execapp::to_sdk_input(raw);
        check(converted.has_value(), "supported motion action was dropped");
        if (!converted) continue;
        const auto& motion = std::get<jl::view::MotionEvent>(*converted);
        check(motion.action == public_action && motion.action_index == raw.action_index,
              "action and action index preserved, including separate hover phases");
        check(motion.x == 12.5F && motion.y == -7 && motion.pointer_count == 2 &&
              motion.event_time_ns == raw.event_time_ns,
              "legacy coordinates derive from first pointer without losing count/time");
    }
    for (const int unsupported : {13, 255}) {
        raw.action = unsupported;
        check(!execapp::to_sdk_input(raw), "unknown motion action is unhandled");
    }
    raw.action = 0x205;
    raw.action_index = 2;
    check(!execapp::to_sdk_input(raw), "out-of-bounds action index rejected at adapter boundary");
    raw.action = 2;
    raw.pointer_count = 0;
    check(!execapp::to_sdk_input(raw), "empty motion payload rejected");
    raw.pointer_count = 17;
    check(!execapp::to_sdk_input(raw), "oversized motion payload rejected");
}

void complete_motion_snapshot() noexcept {
    execapp::InputEvent raw;
    raw.kind = execapp::InputEventKind::Motion;
    raw.action = 0x106;
    raw.action_index = 1;
    raw.pointer_count = 2;
    raw.event_id = 8;
    raw.device_id = 12;
    raw.display_id = 2;
    raw.source = 0x4002;
    raw.flags = 0x120;
    raw.meta_state = 0x40;
    raw.button_state = 0x21;
    raw.action_button = 0x20;
    raw.classification = 5;
    raw.edge_flags = 3;
    raw.x_precision = 0.5F;
    raw.y_precision = 0.25F;
    raw.event_time_ns = 4000000000000;
    raw.down_time_ns = 3999999999000;
    raw.cursor_position = jl::view::MotionEvent::CursorPosition{9, 10};
    auto& first = raw.pointers[0];
    first.id = 31;
    first.tool_type = jl::view::ToolType::eraser();
    first.native_tool_type = 4;
    first.resampled = true;
    first.coordinates = {11, 12, 13, 14, 0.5F};
    first.raw_coordinates = {21, 22, 23, 24, -0.5F};
    first.device_axes.present = (std::uint64_t{1} << 2) | (std::uint64_t{1} << 63);
    first.device_axes.values[2] = 0.75F;
    first.device_axes.values[63] = -123.5F;
    raw.pointers[1].id = 2;
    raw.pointers[1].tool_type = jl::view::ToolType::stylus();
    const auto converted = execapp::to_sdk_input(raw);
    check(converted.has_value(), "complete pointer event translated");
    if (!converted) return;
    const auto motion = std::get<jl::view::MotionEvent>(*converted);
    raw.pointers[0].device_axes.values[2] = 9;
    check(motion.pointers().size() == 2 && motion.find_pointer_index(31) == 0 &&
          motion.find_pointer_index(2) == 1 && !motion.find_pointer_index(0),
          "pointer identities stay independent of array ordering");
    check(motion.pointer_data[motion.action_index].id == 2, "pointer-up identifies changed pointer, not pointer zero");
    check(motion.event_id == 8 && motion.device_id == 12 && motion.display_id == 2 && motion.source == 0x4002,
          "motion event/device/display/source metadata preserved");
    check(motion.flags == 0x120 && motion.meta_state == 0x40 && motion.button_state == 0x21 &&
          motion.action_button == 0x20 && motion.edge_flags == 3 && motion.classification == 5,
          "cancel/modifier/button/edge/classification metadata preserved");
    check(motion.event_time_ns == raw.event_time_ns && motion.down_time_ns == raw.down_time_ns &&
          motion.x_precision == 0.5F && motion.y_precision == 0.25F,
          "motion precision and full monotonic times preserved");
    check(motion.cursor_position && motion.cursor_position->x == 9 && motion.cursor_position->y == 10,
          "cursor coordinates preserved independently of pointer coordinates");
    const auto& pointer = motion.pointer_data[0];
    check(pointer.tool_type == jl::view::ToolType::eraser() && pointer.native_tool_type == 4 && pointer.resampled,
          "tool identity and resampling metadata preserved");
    check(pointer.axis_value(0) == 11 && pointer.axis_value(1) == 12 && pointer.axis_value(27) == 13 &&
          pointer.axis_value(28) == 14 && pointer.axis_value(8) == 0.5F,
          "window coordinate axes supplied by the versioned decoder");
    check(pointer.raw_axis_value(0) == 21 && pointer.raw_axis_value(1) == 22 &&
          pointer.raw_axis_value(27) == 23 && pointer.raw_axis_value(28) == 24 &&
          pointer.raw_axis_value(8) == -0.5F, "compat-raw coordinate axes kept separately");
    check(pointer.axis_value(2) == 0.75F && pointer.raw_axis_value(2) == 0.75F,
          "event owns pressure data after source event changes");
    check(pointer.device_axes.contains(63) && pointer.axis_value(63) == -123.5F,
          "unknown axis 63 survives translation");
    check(!pointer.device_axes.contains(64) && pointer.axis_value(64) == 0 &&
          pointer.axis_value(0xffffffffU) == 0, "axis lookup is bounded without shifting by 64");
    auto invalid = motion;
    invalid.pointer_count = 17;
    check(invalid.pointers().empty() && !invalid.find_pointer_index(31), "public span never exceeds stored pointer array");
}

void control_events() noexcept {
    execapp::InputEvent raw;
    for (const bool state : {false, true}) {
        raw.enabled = state;
        raw.kind = execapp::InputEventKind::Focus;
        check(std::get<jl::view::FocusEvent>(*execapp::to_sdk_input(raw)).focused == state,
              "focus acquire/loss delivered");
        raw.kind = execapp::InputEventKind::Capture;
        check(std::get<jl::view::CaptureEvent>(*execapp::to_sdk_input(raw)).enabled == state,
              "capture acquire/loss delivered");
        raw.kind = execapp::InputEventKind::TouchMode;
        check(std::get<jl::view::TouchModeEvent>(*execapp::to_sdk_input(raw)).enabled == state,
              "touch mode acquire/loss delivered");
    }
    raw.kind = execapp::InputEventKind::Drag;
    raw.x = 4;
    raw.y = 9;
    const auto converted = execapp::to_sdk_input(raw);
    const auto& drag = std::get<jl::view::DragEvent>(*converted);
    check(drag.x == 4 && drag.y == 9 && drag.exiting, "drag coordinates and exit state preserved");
}

} // namespace

int main() noexcept {
    key_fields();
    motion_actions();
    complete_motion_snapshot();
    control_events();
    std::printf("sdk_input_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
