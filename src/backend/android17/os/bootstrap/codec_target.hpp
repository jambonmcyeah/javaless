#pragma once

#include "tools/aidl_codegen/emitter.hpp"

#include <expected>
#include <string_view>

namespace backend::android17::os::detail {

// Android 17 admission policy for the common AIDL emitter. Source hashes and
// semantic evidence are verified by the build before this policy is applied.
// A future version supplies its own target and pinned inputs; it does not
// silently inherit these supported Parcelable entry signatures.
struct CodecTarget final {
    [[nodiscard]] static constexpr tools::aidl::codegen::TargetIdentity identity() noexcept {
        return {"android17-parcel-v1", "backend::android17::os::generated", 1};
    }

    [[nodiscard]] static std::expected<void, tools::aidl::codegen::EmitError> validate(
        const tools::aidl::codegen::Model& model,
        const tools::aidl::codegen::EmitOptions& options) noexcept {
        namespace cg = tools::aidl::codegen;
        if (model.sources.platform != "android17" ||
            model.sources.frontend_revision != "9a94664f74536bf28010207fd1804b04c6435e2c") {
            return std::unexpected(cg::EmitError{cg::EmitErrorCode::invalid_model(), {}, {},
                "Android 17 generation requires its declared platform and pinned AIDL frontend"});
        }
        for (const auto& projection : options.semantic_records) {
            if (projection.sources.platform != "android17" ||
                projection.sources.frontend_revision != model.sources.frontend_revision) {
                return std::unexpected(cg::EmitError{cg::EmitErrorCode::invalid_model(),
                    projection.canonical_name, {}, "Semantic projection belongs to a different platform or frontend"});
            }
            if (projection.reader.name != "readFromParcel" ||
                projection.reader.descriptor != "(Landroid/os/Parcel;)V" ||
                projection.writer.name != "writeToParcel" ||
                projection.writer.descriptor != "(Landroid/os/Parcel;I)V") {
                return std::unexpected(cg::EmitError{cg::EmitErrorCode::unsupported_type(),
                    projection.canonical_name, {}, "Android 17 target does not implement these DEX entry methods"});
            }
        }
        return {};
    }
};

static_assert(tools::aidl::codegen::GenerationTarget<CodecTarget>);

} // namespace backend::android17::os::detail
