#pragma once

#include <backend/contracts/view/surface_control.hpp>
#include <backend/selected.hpp>
#include <sdk/graphics/rgba_frame.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <span>
#include <utility>
#include <variant>

namespace sdk::view {

// Borrowed surface identity. Keep its native owner alive across draw_rgba and
// serialize access. A callback must not release or replace that owner.
template<backend::contracts::view::SurfaceControl::Provider T = backend::DefaultBackend>
class [[clang::trivial_abi]] SurfaceControl final {
    using Native = typename T::SurfaceControl;
    using Hardware = typename T::HardwareBuffer;
    template<backend::contracts::view::SurfaceControl::Callback<graphics::RgbaFrame> Function>
    using Failure = std::variant<typename Native::Error, typename Hardware::Status,
        typename std::invoke_result_t<Function&, graphics::RgbaFrame>::error_type>;

public:
    SurfaceControl() noexcept = default;
    [[clang::always_inline]] explicit SurfaceControl(Native surface) noexcept : native_(surface) {}
    [[clang::always_inline]] void release() noexcept { native_.release(); }
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return native_.valid(); }

    // This CPU-frame convenience uses one fresh RGBA8888 allocation per draw.
    // Its current allocation policy limits each dimension to 4096; it does not
    // restrict other HardwareBuffer formats or native surface operations.
    template<backend::contracts::view::SurfaceControl::Callback<graphics::RgbaFrame> Function>
    [[nodiscard]] std::expected<void, Failure<Function>> draw_rgba(
            core::semantic::Extent extent, Function&& callback) const noexcept {
        using Error = Failure<Function>;
        const auto native_error = [](typename Native::Error error) noexcept {
            return std::unexpected(Error{std::in_place_index<0>, std::move(error)});
        };
        const auto hardware_error = [](typename Hardware::Status status) noexcept {
            return std::unexpected(Error{std::in_place_index<1>, status});
        };
        if (!valid()) return native_error(typename Native::Error{
            Native::Status::invalid_state(), 0, "SurfaceControl is empty"});
        if (extent.width <= 0 || extent.height <= 0 || extent.width > 4096 || extent.height > 4096) {
            return native_error(typename Native::Error{Native::Status::invalid_argument(), 0,
                                                       "RGBA draw dimensions must be within 1..4096"});
        }
        typename Hardware::Usage usage{Hardware::UsageFlag::gpu_sampled(), Hardware::UsageFlag::composer_overlay()};
        usage.set_cpu_write(Hardware::CpuAccess::often());
        auto allocated = Hardware::Buffer::allocate(static_cast<std::uint32_t>(extent.width),
            static_cast<std::uint32_t>(extent.height), 1, Hardware::Format::rgba8_unorm(), usage);
        if (!allocated) return hardware_error(allocated.error());
        auto buffer = std::move(*allocated);
        if (!buffer->valid()) return hardware_error(Hardware::Status::invalid_handle());
        const auto description = buffer->description();
        if (!description) return hardware_error(description.error());
        if (description->width != static_cast<std::uint32_t>(extent.width) ||
            description->height != static_cast<std::uint32_t>(extent.height) || description->layers != 1 ||
            description->format != Hardware::Format::rgba8_unorm() ||
            description->stride_pixels < description->width) {
            return native_error(typename Native::Error{Native::Status::invalid_argument(), 0,
                                                       "Allocated frame has an incompatible image layout"});
        }
        if (description->usage.cpu_write() != Hardware::CpuAccess::rarely() &&
            description->usage.cpu_write() != Hardware::CpuAccess::often()) {
            return hardware_error(Hardware::Status::invalid_argument());
        }
        constexpr auto maximum = std::numeric_limits<std::size_t>::max();
        const auto stride_pixels = static_cast<std::size_t>(description->stride_pixels);
        if (stride_pixels > maximum / 4) return hardware_error(Hardware::Status::overflow());
        const auto stride_bytes = stride_pixels * 4;
        if (description->height > maximum / stride_bytes) return hardware_error(Hardware::Status::overflow());
        auto mapped = buffer->lock(Hardware::CpuAccess::none(), Hardware::CpuAccess::often(), std::nullopt);
        if (!mapped) return hardware_error(mapped.error());
        auto mapping = std::move(*mapped);
        if (!mapping->valid()) return hardware_error(Hardware::Status::bad_address());
        if (mapping->address() == nullptr) {
            auto unlocked = mapping.detach().unlock();
            if (!unlocked) return hardware_error(unlocked.error());
            return hardware_error(Hardware::Status::bad_address());
        }
        graphics::RgbaFrame frame{{static_cast<std::byte*>(mapping->address()), stride_bytes * description->height},
                                  extent, stride_bytes};
        auto drawn = std::invoke(callback, frame);
        // Unlock explicitly even after callback failure, so an ordinary unlock
        // error is observable. That native failure takes precedence. A failed
        // callback never submits pixels; the owned fence is simply released.
        auto unlocked = mapping.detach().unlock();
        if (!unlocked) return hardware_error(unlocked.error());
        if (!drawn) return std::unexpected(Error{std::in_place_index<2>, std::move(drawn.error())});
        auto presented = native_.present(buffer.get(), std::move(*unlocked), extent, 1,
            Native::Visibility::visible(), Native::Transparency::opaque());
        if (!presented) return native_error(std::move(presented.error()));
        return {};
    }

private:
    Native native_{};
};

} // namespace sdk::view
