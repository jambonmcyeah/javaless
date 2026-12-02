#pragma once

#include <javaless/core/build.hpp>

#include <cstdint>
#include <variant>

namespace javaless::view {

enum class KeyAction { down, up };
enum class MotionAction { down, up, move, cancel, pointer_down, pointer_up, hover };

// Key codes currently retain Android's public key-code values. Timestamps are
// nanoseconds on the platform's monotonic input-event clock, not wall time.
struct KeyEvent {
    KeyAction action;
    std::int32_t key_code;
    std::int32_t repeat_count;
    std::int32_t flags;
    std::int64_t event_time_ns;
};

// The software demo backend currently exposes the primary pointer only. Full
// pointer/history/device data remains a requirement in docs/SDL3_PORT.md.
struct MotionEvent {
    MotionAction action;
    float x;
    float y;
    std::int32_t pointer_count;
    std::int64_t event_time_ns;
};

struct FocusEvent { bool focused; };
struct TouchModeEvent { bool enabled; };
struct CaptureEvent { bool enabled; };
struct DragEvent {
    float x;
    float y;
    bool exiting;
};

using InputEvent = std::variant<KeyEvent, MotionEvent, FocusEvent, TouchModeEvent,
                                CaptureEvent, DragEvent>;

} // namespace javaless::view
