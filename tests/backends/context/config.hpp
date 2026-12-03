#pragma once

#include <javaless/backend/contracts.hpp>

#include <expected>
#include <string_view>
#include <utility>

namespace context_fixture {

struct State {
    jl::semantic::Extent extent{3, 2};
    jl::semantic::Capabilities capabilities{
        jl::semantic::Capability::activity_lifecycle(),
        jl::semantic::Capability::software_window()};
    std::string_view package_name = "test.sdk";
    bool alive = true;
    bool reject_redraw = false;
    bool reject_finish = false;
    int redraw_requests = 0;
    int finish_requests = 0;
    int context_releases = 0;
    int window_releases = 0;
};

struct Window {
    using Error = jl::semantic::Error<>;
    using Extent = jl::semantic::Extent;
    State* state = nullptr;

    void release() noexcept {
        if (auto* previous = std::exchange(state, nullptr)) ++previous->window_releases;
    }
    [[nodiscard]] Extent extent() const noexcept {
        return state && state->alive ? state->extent : Extent{0, 0};
    }
    [[nodiscard]] std::expected<void, Error> redraw() const noexcept {
        if (!state || !state->alive) {
            return std::unexpected(Error{Error::Code::invalid_state(), "window is unavailable", 0});
        }
        if (state->reject_redraw) {
            return std::unexpected(Error{Error::Code::platform_error(), "redraw was rejected", 47});
        }
        ++state->redraw_requests;
        return {};
    }
};

struct Context {
    using Error = jl::semantic::Error<>;
    using Window = context_fixture::Window;
    using Capabilities = jl::semantic::Capabilities;
    State* state = nullptr;

    void release() noexcept {
        if (auto* previous = std::exchange(state, nullptr)) ++previous->context_releases;
    }
    [[nodiscard]] Window window() const noexcept { return Window{state}; }
    [[nodiscard]] std::expected<void, Error> finish() const noexcept {
        if (!state || !state->alive) {
            return std::unexpected(Error{Error::Code::invalid_state(), "context is unavailable", 0});
        }
        if (state->reject_finish) {
            return std::unexpected(Error{Error::Code::platform_error(), "finish was rejected", 63});
        }
        ++state->finish_requests;
        return {};
    }
    [[nodiscard]] std::string_view package_name() const noexcept {
        return state && state->alive ? state->package_name : std::string_view{};
    }
    [[nodiscard]] Capabilities capabilities() const noexcept {
        return state && state->alive ? state->capabilities : Capabilities{};
    }
};

struct Provider { using Context = context_fixture::Context; };
static_assert(jl::backend::ContextProvider<Provider>);

} // namespace context_fixture

namespace jl { using DefaultBackend = context_fixture::Provider; }
