#pragma once

#include "tools/aidl_codegen/emitter.hpp"

namespace tools::aidl::codegen {
namespace detail {

// One host-tool dispatch after parsing. This is not a runtime SDK/backend
// function table; generated calls remain constrained, direct invocations.
using Emit = std::expected<GeneratedFiles, EmitError> (*)(const Model&, const EmitOptions&) noexcept;
[[nodiscard]] int run(int argc, char** argv, Emit emit) noexcept;

} // namespace detail

template<GenerationTarget T>
[[nodiscard]] int run(int argc, char** argv) noexcept {
    return detail::run(argc, argv, &emit<T>);
}

} // namespace tools::aidl::codegen
