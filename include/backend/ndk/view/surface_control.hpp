#pragma once

#include <backend/contracts/view/surface_control.hpp>
#include <backend/ndk/hardware/hardware_buffer.hpp>

#include <cstdint>
#include <expected>
#include <string>

struct ASurfaceControl;

namespace backend::ndk::view {

class [[clang::trivial_abi]] SurfaceControl final {
public:
    class [[clang::trivial_abi]] Status final {
    public:
        [[nodiscard]] static constexpr Status invalid_argument() noexcept { return Status(Value::invalid_argument); }
        [[nodiscard]] static constexpr Status invalid_state() noexcept { return Status(Value::invalid_state); }
        [[nodiscard]] static constexpr Status no_memory() noexcept { return Status(Value::no_memory); }
        friend constexpr bool operator==(Status, Status) noexcept = default;
    private:
        enum class Value : std::uint8_t { invalid_argument, invalid_state, no_memory };
        explicit constexpr Status(Value value) noexcept : value_(value) {}
        Value value_;
    };

    struct Error {
        Status code;
        int native_status = 0;
        std::string detail;
    };

    class [[clang::trivial_abi]] Visibility final {
    public:
        [[nodiscard]] static constexpr Visibility visible() noexcept { return Visibility(true); }
        [[nodiscard]] static constexpr Visibility hidden() noexcept { return Visibility(false); }
        friend constexpr bool operator==(Visibility, Visibility) noexcept = default;
    private:
        explicit constexpr Visibility(bool visible) noexcept : visible_(visible) {}
        bool visible_;
    };

    class [[clang::trivial_abi]] Transparency final {
    public:
        [[nodiscard]] static constexpr Transparency opaque() noexcept { return Transparency(true); }
        [[nodiscard]] static constexpr Transparency translucent() noexcept { return Transparency(false); }
        friend constexpr bool operator==(Transparency, Transparency) noexcept = default;
    private:
        explicit constexpr Transparency(bool opaque) noexcept : opaque_(opaque) {}
        bool opaque_;
    };

    SurfaceControl() noexcept = default;
    // Native interop borrows an existing reference. Ordinary copies do not
    // acquire it. Only adopt an owner when transferring a separate obligation.
    explicit SurfaceControl(ASurfaceControl* surface) noexcept : surface_(surface) {}
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return surface_ != nullptr; }
    void release() noexcept;
    [[nodiscard]] std::expected<void, Error> present(hardware::HardwareBuffer::Buffer buffer,
        core::owned<hardware::HardwareBuffer::Fence> fence, core::semantic::Extent extent,
        std::int32_t z_order, Visibility visibility, Transparency transparency) const noexcept;

private:
    ASurfaceControl* surface_ = nullptr;
};

static_assert(backend::contracts::view::SurfaceControl::Component<SurfaceControl, hardware::HardwareBuffer>);
static_assert(sizeof(SurfaceControl) == sizeof(ASurfaceControl*));

} // namespace backend::ndk::view
