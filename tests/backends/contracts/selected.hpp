#pragma once

#include <javaless/backend/context/context.hpp>

// Signature-only selection fixture. No platform operation is implemented.
namespace contract_selection {
struct Window {
    using Error = jl::semantic::Error<>;
    using Extent = jl::semantic::Extent;
    void release() noexcept;
    Extent extent() const noexcept;
    std::expected<void, Error> redraw() const noexcept;
};
struct Context {
    using Error = jl::semantic::Error<>;
    using Window = contract_selection::Window;
    using Capabilities = jl::semantic::Capabilities;
    void release() noexcept;
    Window window() const noexcept;
    std::expected<void, Error> finish() const noexcept;
    std::string_view package_name() const noexcept;
    Capabilities capabilities() const noexcept;
};
struct Provider { using Context = contract_selection::Context; };
} // namespace contract_selection

namespace jl { using DefaultBackend = contract_selection::Provider; }
