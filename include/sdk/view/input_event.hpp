#pragma once

#include <core/build.hpp>

#include <cstdint>
#include <variant>

namespace sdk::view {

class [[clang::trivial_abi]] KeyAction final {
public:
    [[nodiscard]] static constexpr KeyAction down() noexcept { return KeyAction(Value::down); }
    [[nodiscard]] static constexpr KeyAction up() noexcept { return KeyAction(Value::up); }
    friend constexpr bool operator==(KeyAction, KeyAction) noexcept = default;
private:
    enum class Value : std::uint8_t { down, up };
    explicit constexpr KeyAction(Value value) noexcept : value_(value) {}
    Value value_;
};
class [[clang::trivial_abi]] MotionAction final {
public:
    [[nodiscard]] static constexpr MotionAction down() noexcept { return MotionAction(Value::down); }
    [[nodiscard]] static constexpr MotionAction up() noexcept { return MotionAction(Value::up); }
    [[nodiscard]] static constexpr MotionAction move() noexcept { return MotionAction(Value::move); }
    [[nodiscard]] static constexpr MotionAction cancel() noexcept { return MotionAction(Value::cancel); }
    [[nodiscard]] static constexpr MotionAction pointer_down() noexcept { return MotionAction(Value::pointer_down); }
    [[nodiscard]] static constexpr MotionAction pointer_up() noexcept { return MotionAction(Value::pointer_up); }
    [[nodiscard]] static constexpr MotionAction hover() noexcept { return MotionAction(Value::hover); }
    friend constexpr bool operator==(MotionAction, MotionAction) noexcept = default;
private:
    enum class Value : std::uint8_t { down, up, move, cancel, pointer_down, pointer_up, hover };
    explicit constexpr MotionAction(Value value) noexcept : value_(value) {}
    Value value_;
};

// Key codes currently retain Android's public key-code values. Timestamps are
// nanoseconds on the platform's monotonic input-event clock, not wall time.
struct KeyEvent {
    KeyAction action;
    std::int32_t key_code;
    std::int32_t repeat_count;
    std::int32_t flags;
    std::int64_t event_time_ns;
    bool canceled = false;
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

} // namespace sdk::view
