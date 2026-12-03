#pragma once

#include <javaless/core/build.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <variant>

namespace jl::view {

class [[clang::trivial_abi]] KeyAction final {
public:
    [[nodiscard]] static constexpr KeyAction down() noexcept { return KeyAction(Value::down); }
    [[nodiscard]] static constexpr KeyAction up() noexcept { return KeyAction(Value::up); }
    [[nodiscard]] static constexpr KeyAction multiple() noexcept { return KeyAction(Value::multiple); }
    friend constexpr bool operator==(KeyAction, KeyAction) noexcept = default;
private:
    enum class Value : std::uint8_t { down, up, multiple };
    explicit constexpr KeyAction(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] MotionAction final {
public:
    [[nodiscard]] static constexpr MotionAction down() noexcept { return MotionAction(Value::down); }
    [[nodiscard]] static constexpr MotionAction up() noexcept { return MotionAction(Value::up); }
    [[nodiscard]] static constexpr MotionAction move() noexcept { return MotionAction(Value::move); }
    [[nodiscard]] static constexpr MotionAction cancel() noexcept { return MotionAction(Value::cancel); }
    [[nodiscard]] static constexpr MotionAction outside() noexcept { return MotionAction(Value::outside); }
    [[nodiscard]] static constexpr MotionAction pointer_down() noexcept { return MotionAction(Value::pointer_down); }
    [[nodiscard]] static constexpr MotionAction pointer_up() noexcept { return MotionAction(Value::pointer_up); }
    [[nodiscard]] static constexpr MotionAction hover_move() noexcept { return MotionAction(Value::hover_move); }
    [[nodiscard]] static constexpr MotionAction scroll() noexcept { return MotionAction(Value::scroll); }
    [[nodiscard]] static constexpr MotionAction hover_enter() noexcept { return MotionAction(Value::hover_enter); }
    [[nodiscard]] static constexpr MotionAction hover_exit() noexcept { return MotionAction(Value::hover_exit); }
    [[nodiscard]] static constexpr MotionAction button_press() noexcept { return MotionAction(Value::button_press); }
    [[nodiscard]] static constexpr MotionAction button_release() noexcept { return MotionAction(Value::button_release); }
    friend constexpr bool operator==(MotionAction, MotionAction) noexcept = default;
private:
    enum class Value : std::uint8_t {
        down, up, move, cancel, outside, pointer_down, pointer_up, hover_move,
        scroll, hover_enter, hover_exit, button_press, button_release,
    };
    explicit constexpr MotionAction(Value value) noexcept : value_(value) {}
    Value value_;
};

class [[clang::trivial_abi]] ToolType final {
public:
    [[nodiscard]] static constexpr ToolType unknown() noexcept { return ToolType(Value::unknown); }
    [[nodiscard]] static constexpr ToolType finger() noexcept { return ToolType(Value::finger); }
    [[nodiscard]] static constexpr ToolType stylus() noexcept { return ToolType(Value::stylus); }
    [[nodiscard]] static constexpr ToolType mouse() noexcept { return ToolType(Value::mouse); }
    [[nodiscard]] static constexpr ToolType eraser() noexcept { return ToolType(Value::eraser); }
    [[nodiscard]] static constexpr ToolType palm() noexcept { return ToolType(Value::palm); }
    friend constexpr bool operator==(ToolType, ToolType) noexcept = default;
private:
    enum class Value : std::uint8_t { unknown, finger, stylus, mouse, eraser, palm };
    explicit constexpr ToolType(Value value) noexcept : value_(value) {}
    Value value_;
};

// Allocation-free value snapshots. The Android 17 backend reports at most 16
// pointers. Axis IDs use Android's public AMOTION_EVENT_AXIS_* numbering,
// independently of its private packed wire representation. Unrecognized axes
// remain readable, rather than being silently discarded.
inline constexpr std::size_t max_motion_pointers = 16;
inline constexpr std::size_t max_motion_axes = 64;

struct AxisValues {
    std::array<float, max_motion_axes> values{};
    // Bit N describes public axis N, not Android's private wire bit ordering.
    std::uint64_t present = 0;

    [[nodiscard]] [[clang::always_inline]] constexpr bool contains(std::uint32_t axis) const noexcept {
        return axis < values.size() && (present & (std::uint64_t{1} << axis)) != 0;
    }
    [[nodiscard]] [[clang::always_inline]] constexpr float value(std::uint32_t axis) const noexcept {
        return contains(axis) ? values[axis] : 0.0F;
    }
};

struct MotionCoordinates {
    float x = 0;
    float y = 0;
    float relative_x = 0;
    float relative_y = 0;
    float orientation = 0;
};

struct MotionPointer {
    std::int32_t id = 0;
    ToolType tool_type = ToolType::unknown();
    // Retain an unrecognized manufacturer's code alongside unknown().
    std::int32_t native_tool_type = 0;
    bool resampled = false;
    AxisValues device_axes;
    MotionCoordinates coordinates;
    // Android getRawAxisValue uses display-oriented "compat raw" coordinates,
    // which can differ from both window coordinates and device axes.
    MotionCoordinates raw_coordinates;

    [[nodiscard]] [[clang::always_inline]] constexpr float axis_value(std::uint32_t axis) const noexcept {
        return coordinate_axis(coordinates, axis);
    }
    [[nodiscard]] [[clang::always_inline]] constexpr float raw_axis_value(std::uint32_t axis) const noexcept {
        return coordinate_axis(raw_coordinates, axis);
    }
private:
    [[nodiscard]] constexpr float coordinate_axis(const MotionCoordinates& coords, std::uint32_t axis) const noexcept {
        switch (axis) {
            case 0: return coords.x;
            case 1: return coords.y;
            case 8: return coords.orientation;
            case 27: return coords.relative_x;
            case 28: return coords.relative_y;
            default: return device_axes.value(axis);
        }
    }
};

// Key/scancode, source, flags, modifiers and button masks retain Android's
// public numeric metadata. Timestamps are monotonic nanoseconds, not wall time.
// Text/IME is separate: a key packet does not contain Unicode text.
struct KeyEvent {
    KeyAction action = KeyAction::down();
    std::int32_t key_code = 0;
    std::int32_t repeat_count = 0;
    std::int32_t flags = 0;
    std::int64_t event_time_ns = 0;
    std::int64_t down_time_ns = 0;
    std::int32_t event_id = 0;
    std::int32_t device_id = 0;
    std::int32_t display_id = 0;
    std::uint32_t source = 0;
    std::int32_t scan_code = 0;
    std::int32_t meta_state = 0;
};

struct MotionEvent {
    MotionAction action = MotionAction::down();
    // Compatibility aliases derived from pointer_data[0].coordinates.
    float x = 0;
    float y = 0;
    std::uint32_t pointer_count = 0;
    std::int64_t event_time_ns = 0;
    std::int64_t down_time_ns = 0;
    std::int32_t event_id = 0;
    std::int32_t device_id = 0;
    std::int32_t display_id = 0;
    std::uint32_t source = 0;
    std::int32_t flags = 0;
    std::int32_t meta_state = 0;
    std::int32_t button_state = 0;
    std::int32_t action_button = 0;
    std::int32_t edge_flags = 0;
    // Public AMOTION_EVENT_CLASSIFICATION_* value, including unknown extensions.
    std::uint8_t classification = 0;
    std::uint32_t action_index = 0;
    float x_precision = 0;
    float y_precision = 0;
    struct CursorPosition { float x; float y; };
    // Missing cursor position is distinct from a cursor at (0, 0).
    std::optional<CursorPosition> cursor_position;
    std::array<MotionPointer, max_motion_pointers> pointer_data{};

    [[nodiscard]] constexpr std::span<const MotionPointer> pointers() const noexcept {
        return {pointer_data.data(), pointer_count <= pointer_data.size() ? pointer_count : 0};
    }
    [[nodiscard]] constexpr std::optional<std::size_t> find_pointer_index(std::int32_t id) const noexcept {
        const auto values = pointers();
        for (std::size_t index = 0; index < values.size(); ++index) {
            if (values[index].id == id) return index;
        }
        return std::nullopt;
    }
};

struct FocusEvent { bool focused; };
struct TouchModeEvent { bool enabled; };
struct CaptureEvent { bool enabled; };
struct DragEvent { float x; float y; bool exiting; };

using InputEvent = std::variant<KeyEvent, MotionEvent, FocusEvent, TouchModeEvent,
                                CaptureEvent, DragEvent>;

} // namespace jl::view
