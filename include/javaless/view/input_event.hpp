#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>

#include <cstdint>
#include <variant>

namespace jl::view {

template<backend::Backend T = DefaultBackend>
struct InputActions {
    enum class Key { down, up };
    enum class Motion { down, up, move, cancel, pointer_down, pointer_up, hover };
};

template<backend::Backend T = DefaultBackend>
using KeyAction = typename InputActions<T>::Key;
template<backend::Backend T = DefaultBackend>
using MotionAction = typename InputActions<T>::Motion;

// Key codes currently retain Android's public key-code values. Timestamps are
// nanoseconds on the platform's monotonic input-event clock, not wall time.
template<backend::Backend T = DefaultBackend>
struct KeyEvent {
    KeyAction<T> action;
    std::int32_t key_code;
    std::int32_t repeat_count;
    std::int32_t flags;
    std::int64_t event_time_ns;
};

// The software demo backend currently exposes the primary pointer only. Full
// pointer/history/device data remains a requirement in docs/SDL3_PORT.md.
template<backend::Backend T = DefaultBackend>
struct MotionEvent {
    MotionAction<T> action;
    float x;
    float y;
    std::int32_t pointer_count;
    std::int64_t event_time_ns;
};

template<backend::Backend T = DefaultBackend>
struct FocusEvent { bool focused; };
template<backend::Backend T = DefaultBackend>
struct TouchModeEvent { bool enabled; };
template<backend::Backend T = DefaultBackend>
struct CaptureEvent { bool enabled; };
template<backend::Backend T = DefaultBackend>
struct DragEvent {
    float x;
    float y;
    bool exiting;
};

template<backend::Backend T = DefaultBackend>
using InputEvent = std::variant<KeyEvent<T>, MotionEvent<T>, FocusEvent<T>, TouchModeEvent<T>,
                                CaptureEvent<T>, DragEvent<T>>;

} // namespace jl::view
