#pragma once

#include <javaless/backend/contracts.hpp>

#include <cstdint>
#include <string_view>
#include <thread>
#include <type_traits>

struct AIBinder;

namespace jl::backend::android17 {

// Owned by the native application runtime. Access, including teardown, stays
// on application_thread. Binder callbacks enqueue events instead of touching
// this state. The Binder objects and package storage outlive every Context view.
struct ContextState final {
    std::thread::id application_thread = std::this_thread::get_id();
    semantic::Extent extent{};
    semantic::Capabilities capabilities{};
    std::string_view package_name;
    AIBinder* activity_controller = nullptr;
    AIBinder* activity_token = nullptr;
    std::uint32_t finish_transaction = 0;
    int wake_fd = -1;
    bool window_alive = false;
    bool destroyed = false;
    bool redraw_requested = false;
};

class Context;

class [[clang::trivial_abi]] Window final {
public:
    using Error = semantic::Error<>;
    using Extent = semantic::Extent;

    constexpr Window() noexcept = default;
    [[nodiscard]] [[clang::always_inline]] constexpr Extent extent() const noexcept {
        return state_ && state_->window_alive && !state_->destroyed ? state_->extent : Extent{};
    }
    [[nodiscard]] std::expected<void, Error> redraw() const noexcept;
    // Context and Window borrow runtime-owned state; clearing a view never
    // finishes an activity or releases the runtime's Binder references.
    [[clang::always_inline]] constexpr void release() noexcept { state_ = nullptr; }

private:
    friend class Context;
    explicit constexpr Window(ContextState* state) noexcept : state_(state) {}
    ContextState* state_ = nullptr;
};

class [[clang::trivial_abi]] Context final {
public:
    using Error = semantic::Error<>;
    using Window = android17::Window;
    using Capabilities = semantic::Capabilities;

    constexpr Context() noexcept = default;
    explicit constexpr Context(ContextState& state) noexcept : state_(&state) {}
    [[nodiscard]] [[clang::always_inline]] constexpr Window window() const noexcept {
        return Window(state_);
    }
    [[nodiscard]] std::expected<void, Error> finish() const noexcept;
    [[nodiscard]] [[clang::always_inline]] constexpr std::string_view package_name() const noexcept {
        return state_ ? state_->package_name : std::string_view{};
    }
    [[nodiscard]] [[clang::always_inline]] constexpr Capabilities capabilities() const noexcept {
        return state_ ? state_->capabilities : Capabilities{};
    }
    [[clang::always_inline]] constexpr void release() noexcept { state_ = nullptr; }

private:
    ContextState* state_ = nullptr;
};

static_assert(backend::Window<Window>);
static_assert(backend::Context<Context>);
static_assert(sizeof(Window) == sizeof(void*));
static_assert(sizeof(Context) == sizeof(void*));
static_assert(std::is_trivially_copyable_v<Window>);
static_assert(std::is_trivially_copyable_v<Context>);

} // namespace jl::backend::android17
