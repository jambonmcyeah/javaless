#pragma once

#include "backend/android17/os/parcel/codec_module.hpp"
#include "android17_rect_bindings.hpp"

#include <backend/android17/os/bundle_codec.hpp>

namespace backend::android17::os {

// This is the generated semantic value, with no independently maintained C++
// layout. The SDK Parcel customization invokes the same native entries used
// for framework traffic; no compiler or DEX dependency reaches this header.
using RectValue = javaless_codec_v1_nandroid17_5frect_nandroid_2egraphics_2eRect;

template<>
struct ParcelCodec<RectValue> final {
    using Error = CodecError;
    [[nodiscard]] static std::expected<RectValue, Error> read(backend::ndk::os::Parcel& parcel) noexcept;
    [[nodiscard]] static std::expected<void, Error> write(
        backend::ndk::os::Parcel& parcel, const RectValue& value) noexcept;
};

namespace detail {

// Install once before starting Binder workers. The module and exact typed
// entries remain alive until process exit; each call owns an independent
// bounded context and borrows only the caller's exclusive Parcel cursor.
[[nodiscard]] std::expected<void, CodecModuleError> install_rect_codec(
    const CodecArtifact& artifact, int inherited_descriptor) noexcept;
[[nodiscard]] std::expected<RectValue, CodecError> read_rect_codec(const AParcel* parcel) noexcept;
[[nodiscard]] std::expected<void, CodecError> write_rect_codec(
    AParcel* parcel, const RectValue& value) noexcept;
[[nodiscard]] std::expected<void, CodecError> verify_rect_codec_roundtrip() noexcept;

} // namespace detail
} // namespace backend::android17::os
