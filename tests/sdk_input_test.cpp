#include "integration/android17/sdk_input.h"

#include <array>
#include <cstdio>
#include <variant>

namespace {

int checks = 0;
int failures = 0;

bool check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
    return condition;
}

void key_fields() noexcept {
    execapp::InputEvent raw;
    raw.kind = execapp::InputEventKind::Key;
    raw.action = 1;
    raw.key_code = 4;
    raw.repeat_count = 7;
    raw.flags = 0x20;
    raw.event_time_ns = 1234567890123LL;
    const auto converted = execapp::to_sdk_input(raw);
    if (!check(converted.has_value(), "key event was not translated")) return;
    const auto& key = std::get<javaless::view::KeyEvent<>>(*converted);
    check(key.action == javaless::view::KeyAction<>::up && key.key_code == 4 &&
          key.repeat_count == 7 && key.flags == 0x20 && key.event_time_ns == 1234567890123LL,
          "public key event lost action, repeat, cancellation, or timestamp data");
    raw.action = 2;
    check(!execapp::to_sdk_input(raw), "unsupported key action was fabricated as key-up");
}

void motion_actions() noexcept {
    using MotionAction = javaless::view::MotionAction<>;
    const std::array cases{
        std::pair{0, MotionAction::down}, std::pair{1, MotionAction::up},
        std::pair{2, MotionAction::move}, std::pair{3, MotionAction::cancel},
        std::pair{0x105, MotionAction::pointer_down}, std::pair{0x106, MotionAction::pointer_up},
        std::pair{7, MotionAction::hover}, std::pair{9, MotionAction::hover},
        std::pair{10, MotionAction::hover},
    };
    execapp::InputEvent raw;
    raw.kind = execapp::InputEventKind::Motion;
    raw.x = 12.5F;
    raw.y = -7.0F;
    raw.pointer_count = 2;
    raw.event_time_ns = 918273645;
    for (const auto& [wire_action, public_action] : cases) {
        raw.action = wire_action;
        const auto converted = execapp::to_sdk_input(raw);
        if (!check(converted.has_value(), "supported motion action was dropped")) continue;
        const auto& motion = std::get<javaless::view::MotionEvent<>>(*converted);
        check(motion.action == public_action && motion.x == 12.5F && motion.y == -7.0F &&
              motion.pointer_count == 2 && motion.event_time_ns == 918273645,
              "public motion event lost action, coordinates, count, or timestamp");
    }
    for (const int unsupported : {4, 8, 11, 12, 255}) {
        raw.action = unsupported;
        check(!execapp::to_sdk_input(raw), "unsupported motion action was fabricated as pointer input");
    }
}

void control_events() noexcept {
    execapp::InputEvent raw;
    raw.enabled = true;
    raw.kind = execapp::InputEventKind::Focus;
    check(std::get<javaless::view::FocusEvent<>>(*execapp::to_sdk_input(raw)).focused,
          "focus state was lost");
    raw.kind = execapp::InputEventKind::Capture;
    check(std::get<javaless::view::CaptureEvent<>>(*execapp::to_sdk_input(raw)).enabled,
          "capture state was lost");
    raw.kind = execapp::InputEventKind::TouchMode;
    check(std::get<javaless::view::TouchModeEvent<>>(*execapp::to_sdk_input(raw)).enabled,
          "touch mode state was lost");
    raw.kind = execapp::InputEventKind::Drag;
    raw.x = 4;
    raw.y = 9;
    const auto converted = execapp::to_sdk_input(raw);
    const auto& drag = std::get<javaless::view::DragEvent<>>(*converted);
    check(drag.x == 4 && drag.y == 9 && drag.exiting, "drag coordinates or exit state were lost");
}

} // namespace

int main() noexcept {
    key_fields();
    motion_actions();
    control_events();
    std::printf("SDK input translation: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
