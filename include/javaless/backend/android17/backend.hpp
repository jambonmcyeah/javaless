#pragma once

#include <javaless/backend/contracts.hpp>
#include <javaless/ndk/hardware_buffer.hpp>

namespace execapp {

class Runtime;
struct Android17Domain {};

// Runtime owns this immobile state and refreshes extent after window changes
// before application callbacks. The public facade never exposes it.
struct SdkBackendState final {
    using Types = javaless::backend::ContextTypes<Android17Domain>;

    SdkBackendState(javaless::ref<Runtime> owner, std::string_view package,
                    Types::Capabilities supported = {}) noexcept
        : runtime(owner), package_name(package), capabilities(supported) {}
    SdkBackendState(const SdkBackendState&) = delete;
    SdkBackendState(SdkBackendState&&) = delete;
    SdkBackendState& operator=(const SdkBackendState&) = delete;
    SdkBackendState& operator=(SdkBackendState&&) = delete;

    javaless::ref<Runtime> runtime;
    Types::Extent extent{};
    std::string_view package_name;
    Types::Capabilities capabilities;
};

struct Android17Backend : javaless::backend::ContextTypes<Android17Domain> {
    using State = SdkBackendState;
    using HardwareBuffer = javaless::ndk::HardwareBuffer;
    using RgbaMapping = javaless::ndk::RgbaMapping;
    using SyncFence = javaless::ndk::SyncFence;
    inline static constexpr auto kind = javaless::backend::Kind::android17;

    [[nodiscard]] static JAVALESS_FORCE_INLINE Extent extent(javaless::ref<const State> state) noexcept {
        return state->extent;
    }
    [[nodiscard]] static JAVALESS_FORCE_INLINE std::string_view package_name(javaless::ref<const State> state) noexcept {
        return state->package_name;
    }
    [[nodiscard]] static JAVALESS_FORCE_INLINE Capabilities capabilities(javaless::ref<const State> state) noexcept {
        return state->capabilities;
    }
    // Direct static leaves defined with Runtime. Cross-TU body inlining needs
    // LTO; frontend forwarding is inline and has no dynamic backend dispatch.
    [[nodiscard]] static Status redraw(javaless::ref<State> state) noexcept;
    [[nodiscard]] static Status finish(javaless::ref<State> state) noexcept;
};

static_assert(javaless::backend::ContextBackend<Android17Backend>);
static_assert(javaless::backend::HardwareBufferProvider<Android17Backend>);

} // namespace execapp
