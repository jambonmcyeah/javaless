#pragma once

#include "tools/aidl_codegen/emitter.hpp"

namespace tests::aidl::codegen {

// A host emission fixture, not an Android version implementation. Tests may
// feed several source revisions without claiming device-wire compatibility.
struct FixtureTarget {
    [[nodiscard]] static constexpr tools::aidl::codegen::TargetIdentity identity() noexcept {
        return {"host-source-fixture-v1", "fixture::generated", 1};
    }
    [[nodiscard]] static std::expected<void, tools::aidl::codegen::EmitError> validate(
        const tools::aidl::codegen::Model&, const tools::aidl::codegen::EmitOptions&) noexcept {
        return {};
    }
};

static_assert(tools::aidl::codegen::GenerationTarget<FixtureTarget>);

} // namespace tests::aidl::codegen
