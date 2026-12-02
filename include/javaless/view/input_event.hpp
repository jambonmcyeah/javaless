#pragma once

#include <javaless/backend/selected.hpp>

#include <cstdint>
#include <variant>

namespace javaless::view {

template<class T>
struct InputActions {
    enum class Key { down, up };
    enum class Motion { down, up, move, cancel, pointer_down, pointer_up, hover };
};

template<class T = Backend>
using KeyAction = typename InputActions<T>::Key;
template<class T = Backend>
using MotionAction = typename InputActions<T>::Motion;

// Key codes currently retain Android's public key-code values. Timestamps are
// nanoseconds on the platform's monotonic input-event clock, not wall time.
template<class T = Backend>
struct KeyEvent {
    KeyAction<T> action;
    std::int32_t key_code;
    std::int32_t repeat_count;
    std::int32_t flags;
    std::int64_t event_time_ns;
};

// The software demo backend currently exposes the primary pointer only. Full
// pointer/history/device data remains a requirement in docs/SDL3_PORT.md.
template<class T = Backend>
struct MotionEvent {
    MotionAction<T> action;
    float x;
    float y;
    std::int32_t pointer_count;
    std::int64_t event_time_ns;
};

template<class T = Backend>
struct FocusEvent { bool focused; };
template<class T = Backend>
struct TouchModeEvent { bool enabled; };
template<class T = Backend>
struct CaptureEvent { bool enabled; };
template<class T = Backend>
struct DragEvent {
    float x;
    float y;
    bool exiting;
};

template<class T = Backend>
using InputEvent = std::variant<KeyEvent<T>, MotionEvent<T>, FocusEvent<T>, TouchModeEvent<T>,
                                CaptureEvent<T>, DragEvent<T>>;

} // namespace javaless::view
