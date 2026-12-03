#include "backend/android17/view/runtime/sdk_input.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <variant>

namespace {

void check(bool condition, const char* message) noexcept {
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

void key_fields() noexcept {
    backend::android17::view::InputChannel::Event raw;
    raw.kind = backend::android17::view::InputChannel::Kind::key();
    raw.action = 1;
    raw.key_code = 4;
    raw.repeat_count = 7;
    raw.flags = 0x20;
    raw.event_time_ns = 1234567890123LL;
    const auto converted = backend::android17::view::detail::to_sdk_input(raw);
    check(converted.has_value(), "key event was not translated");
    const auto& key = std::get<sdk::view::KeyEvent>(*converted);
    check(key.action == sdk::view::KeyAction::up() && key.key_code == 4 &&
          key.repeat_count == 7 && key.flags == 0x20 && key.event_time_ns == 1234567890123LL,
          "public key event lost action, repeat, cancellation, or timestamp data");
    raw.action = 2;
    check(!backend::android17::view::detail::to_sdk_input(raw), "unsupported key action was fabricated as key-up");
}

void motion_actions() noexcept {
    using sdk::view::MotionAction;
    const std::array cases{
        std::pair{0, MotionAction::down()}, std::pair{1, MotionAction::up()},
        std::pair{2, MotionAction::move()}, std::pair{3, MotionAction::cancel()},
        std::pair{0x105, MotionAction::pointer_down()}, std::pair{0x106, MotionAction::pointer_up()},
        std::pair{7, MotionAction::hover()}, std::pair{9, MotionAction::hover()},
        std::pair{10, MotionAction::hover()},
    };
    backend::android17::view::InputChannel::Event raw;
    raw.kind = backend::android17::view::InputChannel::Kind::motion();
    raw.x = 12.5F;
    raw.y = -7.0F;
    raw.pointer_count = 2;
    raw.event_time_ns = 918273645;
    for (const auto& [wire_action, public_action] : cases) {
        raw.action = wire_action;
        const auto converted = backend::android17::view::detail::to_sdk_input(raw);
        check(converted.has_value(), "supported motion action was dropped");
        const auto& motion = std::get<sdk::view::MotionEvent>(*converted);
        check(motion.action == public_action && motion.x == 12.5F && motion.y == -7.0F &&
              motion.pointer_count == 2 && motion.event_time_ns == 918273645,
              "public motion event lost action, coordinates, count, or timestamp");
    }
    for (const int unsupported : {4, 8, 11, 12, 255}) {
        raw.action = unsupported;
        check(!backend::android17::view::detail::to_sdk_input(raw), "unsupported motion action was fabricated as pointer input");
    }
}

void control_events() noexcept {
    backend::android17::view::InputChannel::Event raw;
    raw.enabled = true;
    raw.kind = backend::android17::view::InputChannel::Kind::focus();
    check(std::get<sdk::view::FocusEvent>(*backend::android17::view::detail::to_sdk_input(raw)).focused,
          "focus state was lost");
    raw.kind = backend::android17::view::InputChannel::Kind::capture();
    check(std::get<sdk::view::CaptureEvent>(*backend::android17::view::detail::to_sdk_input(raw)).enabled,
          "capture state was lost");
    raw.kind = backend::android17::view::InputChannel::Kind::touch_mode();
    check(std::get<sdk::view::TouchModeEvent>(*backend::android17::view::detail::to_sdk_input(raw)).enabled,
          "touch mode state was lost");
    raw.kind = backend::android17::view::InputChannel::Kind::drag();
    raw.x = 4;
    raw.y = 9;
    const auto converted = backend::android17::view::detail::to_sdk_input(raw);
    const auto& drag = std::get<sdk::view::DragEvent>(*converted);
    check(drag.x == 4 && drag.y == 9 && drag.exiting, "drag coordinates or exit state were lost");
}

} // namespace

int main() noexcept {
    key_fields();
    motion_actions();
    control_events();
    std::puts("SDK input translation tests passed");
    return 0;
}
