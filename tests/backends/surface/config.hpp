#pragma once

#include "tests/backends/hardware/fixture.hpp"

#include <backend/contracts/view/surface_control.hpp>

#include <optional>
#include <string>

namespace surface_fixture {

class Native final {
public:
    class Status final {
    public:
        static Status invalid_argument() noexcept { return Status(91); }
        static Status invalid_state() noexcept { return Status(271); }
        static Status submission_failed() noexcept { return Status(801); }
        friend bool operator==(Status, Status) noexcept = default;
    private:
        explicit Status(int value) noexcept : value_(value) {}
        int value_;
    };
    struct Error {
        Status code;
        int native_status;
        std::string detail;
    };
    class Visibility final {
    public:
        static Visibility visible() noexcept { return Visibility(true); }
        static Visibility hidden() noexcept { return Visibility(false); }
        friend bool operator==(Visibility, Visibility) noexcept = default;
    private:
        explicit Visibility(bool value) noexcept : value_(value) {}
        bool value_;
    };
    class Transparency final {
    public:
        static Transparency opaque() noexcept { return Transparency(true); }
        static Transparency translucent() noexcept { return Transparency(false); }
        friend bool operator==(Transparency, Transparency) noexcept = default;
    private:
        explicit Transparency(bool value) noexcept : value_(value) {}
        bool value_;
    };
    struct State {
        int submissions = 0;
        int releases = 0;
        bool observed_unlocked = false;
        bool observed_fence = false;
        bool observed_usage = false;
        core::semantic::Extent extent{};
        std::int32_t z_order = 0;
        Visibility visibility = Visibility::hidden();
        Transparency transparency = Transparency::translucent();
        std::optional<Error> failure;
    };

    Native() noexcept = default;
    explicit Native(State& state) noexcept : state_(&state) {}
    bool valid() const noexcept { return state_ != nullptr; }
    void release() noexcept { if (auto* previous = std::exchange(state_, nullptr)) ++previous->releases; }

    std::expected<void, Error> present(hardware_fixture::HardwareBuffer::Buffer buffer,
            core::owned<hardware_fixture::HardwareBuffer::Fence> fence, core::semantic::Extent extent,
            std::int32_t z_order, Visibility visibility, Transparency transparency) const noexcept {
        using Hardware = hardware_fixture::HardwareBuffer;
        ++state_->submissions;
        state_->observed_unlocked = Hardware::counts.unmaps == 1;
        state_->observed_fence = fence->has_fence();
        const auto description = buffer.description();
        state_->observed_usage = description && description->usage.cpu_write() == Hardware::CpuAccess::often() &&
            description->usage.cpu_read() == Hardware::CpuAccess::none() &&
            description->usage.supports(Hardware::UsageFlag::gpu_sampled()) &&
            description->usage.supports(Hardware::UsageFlag::composer_overlay());
        state_->extent = extent;
        state_->z_order = z_order;
        state_->visibility = visibility;
        state_->transparency = transparency;
        if (state_->failure) return std::unexpected(*state_->failure);
        return {};
    }

private:
    State* state_ = nullptr;
};

struct Provider {
    using HardwareBuffer = hardware_fixture::HardwareBuffer;
    using SurfaceControl = Native;
    using Audio = int;
};
static_assert(backend::contracts::view::SurfaceControl::Provider<Provider>);

} // namespace surface_fixture

namespace backend { using DefaultBackend = surface_fixture::Provider; }
