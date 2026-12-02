#pragma once

#include <javaless/backend/contracts.hpp>
#include <javaless/backend/ndk/hardware_buffer.hpp>

namespace execapp {

class Runtime;
struct Android17Domain {};

// Runtime owns this immobile state and refreshes extent after window changes
// before application callbacks. The public facade never exposes it.
struct SdkBackendState final {
    using Types = jl::backend::ContextTypes<Android17Domain>;

    SdkBackendState(jl::ref<Runtime> owner, std::string_view package,
                    Types::Capabilities supported = {}) noexcept
        : runtime(owner), package_name(package), capabilities(supported) {}
    SdkBackendState(const SdkBackendState&) = delete;
    SdkBackendState(SdkBackendState&&) = delete;
    SdkBackendState& operator=(const SdkBackendState&) = delete;
    SdkBackendState& operator=(SdkBackendState&&) = delete;

    jl::ref<Runtime> runtime;
    Types::Extent extent{};
    std::string_view package_name;
    Types::Capabilities capabilities;
};

struct Android17Backend : jl::backend::ContextTypes<Android17Domain> {
    using State = SdkBackendState;
    using HardwareBuffer = jl::backend::ndk::HardwareBuffer;
    using RgbaMapping = jl::backend::ndk::RgbaMapping;
    using SyncFence = jl::backend::ndk::SyncFence;
    inline static constexpr auto kind = jl::backend::Kind::android17;

    [[nodiscard]] [[clang::always_inline]] static inline Extent extent(jl::ref<const State> state) noexcept {
        return state->extent;
    }
    [[nodiscard]] [[clang::always_inline]] static inline std::string_view package_name(jl::ref<const State> state) noexcept {
        return state->package_name;
    }
    [[nodiscard]] [[clang::always_inline]] static inline Capabilities capabilities(jl::ref<const State> state) noexcept {
        return state->capabilities;
    }
    // Direct static leaves defined with Runtime. Cross-TU body inlining needs
    // LTO; frontend forwarding is inline and has no dynamic backend dispatch.
    [[nodiscard]] static Status redraw(jl::ref<State> state) noexcept;
    [[nodiscard]] static Status finish(jl::ref<State> state) noexcept;
};

static_assert(jl::backend::ContextBackend<Android17Backend>);
static_assert(jl::backend::HardwareBufferProvider<Android17Backend>);

} // namespace execapp
