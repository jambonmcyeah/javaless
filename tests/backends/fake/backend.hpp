#pragma once

#include <javaless/backend/contracts.hpp>

#include <optional>
#include <utility>

namespace javaless::testing::fake {

struct Domain {};
using Types = backend::ContextTypes<Domain>;

struct State final {
    Types::Extent extent{3, 2};
    std::string_view package_name = "test.sdk";
    Types::Capabilities capabilities{Types::Capability::activity_lifecycle()};
    int redraw_calls = 0;
    int finish_calls = 0;
    std::optional<Types::Error> redraw_error;
    std::optional<Types::Error> finish_error;
};

struct Backend : Types {
    using State = fake::State;
    inline static constexpr auto kind = backend::Kind::test;

    [[nodiscard]] static Extent extent(ref<const State> state) noexcept { return state->extent; }
    [[nodiscard]] static std::string_view package_name(ref<const State> state) noexcept {
        return state->package_name;
    }
    [[nodiscard]] static Capabilities capabilities(ref<const State> state) noexcept {
        return state->capabilities;
    }
    [[nodiscard]] static Status redraw(ref<State> state) noexcept {
        ++state->redraw_calls;
        if (state->redraw_error) {
            auto error = std::move(*state->redraw_error);
            state->redraw_error.reset();
            return std::unexpected(std::move(error));
        }
        return {};
    }
    [[nodiscard]] static Status finish(ref<State> state) noexcept {
        ++state->finish_calls;
        if (state->finish_error) {
            auto error = std::move(*state->finish_error);
            state->finish_error.reset();
            return std::unexpected(std::move(error));
        }
        return {};
    }
};

static_assert(backend::ContextBackend<Backend>);

} // namespace javaless::testing::fake
