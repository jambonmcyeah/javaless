#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/ndk/hardware_buffer.hpp>
#include <javaless/backend/ndk/parcel.hpp>

namespace execapp { class Runtime; }

namespace jl::backend::android17 {

struct Domain {};

// Runtime owns this immobile state and refreshes extent after window changes
// before application callbacks. The public facade never exposes it.
struct State final {
    using Types = backend::ContextTypes<Domain>;

    State(ref<execapp::Runtime> owner, std::string_view package,
          Types::Capabilities supported = {}) noexcept
        : runtime(owner), package_name(package), capabilities(supported) {}
    State(const State&) = delete;
    State(State&&) = delete;
    State& operator=(const State&) = delete;
    State& operator=(State&&) = delete;

    ref<execapp::Runtime> runtime;
    Types::Extent extent{};
    std::string_view package_name;
    Types::Capabilities capabilities;
};

struct Provider : backend::ContextTypes<Domain> {
    using State = android17::State;
    using HardwareBuffer = ndk::HardwareBuffer;
    using Parcel = ndk::Parcel;

    [[nodiscard]] [[clang::always_inline]] static inline Extent extent(ref<const State> state) noexcept {
        return state->extent;
    }
    [[nodiscard]] [[clang::always_inline]] static inline std::string_view package_name(ref<const State> state) noexcept {
        return state->package_name;
    }
    [[nodiscard]] [[clang::always_inline]] static inline Capabilities capabilities(ref<const State> state) noexcept {
        return state->capabilities;
    }
    // Direct static leaves defined with Runtime. Cross-TU body inlining needs
    // LTO; frontend forwarding is inline and has no dynamic backend dispatch.
    [[nodiscard]] static Status redraw(ref<State> state) noexcept;
    [[nodiscard]] static Status finish(ref<State> state) noexcept;
};

static_assert(backend::Backend<Provider>);

} // namespace jl::backend::android17
