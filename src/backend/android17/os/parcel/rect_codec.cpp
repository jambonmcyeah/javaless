#include "backend/android17/os/parcel/rect_codec.hpp"
#include "backend/android17/os/parcel/parcel_reader.hpp"

#include <backend/android17/android17.h>
#include <sdk/os/parcel.hpp>

#include <atomic>
#include <mutex>
#include <utility>

namespace backend::android17::os {
namespace detail {
namespace {

namespace generated_rect = generated::nandroid17_5frect;
using ReadEntry = decltype(&javaless_codec_v1_nandroid17_5frect_nandroid_2egraphics_2eRect_read_value);
using WriteEntry = decltype(&javaless_codec_v1_nandroid17_5frect_nandroid_2egraphics_2eRect_write_value);

struct RectModule {
    core::owned<CodecModule> module;
    ReadEntry read = nullptr;
    WriteEntry write = nullptr;
};

RectModule module;
std::mutex installation_mutex;
std::atomic<const RectModule*> installed = nullptr;

[[nodiscard]] CodecError transport_error(const core::semantic::ParcelError& error,
                                         std::string_view operation) noexcept {
    return CodecError{CodecStatus::parcel_error(), operation, 0, error.position,
                      error, 0, 0, error.native_status};
}

} // namespace

std::expected<void, CodecModuleError> install_rect_codec(
    const CodecArtifact& artifact, int inherited_descriptor) noexcept {
    const std::lock_guard lock(installation_mutex);
    if (installed.load(std::memory_order_acquire) != nullptr)
        return std::unexpected(CodecModuleError{CodecModuleErrorCode::invalid_abi(),
            "install Rect codec", "a generated Rect module is already installed"});
    auto loaded = CodecModule::load(artifact, inherited_descriptor, generated_rect::schema_id);
    if (!loaded) return std::unexpected(std::move(loaded.error()));
    const auto read = reinterpret_cast<ReadEntry>(loaded->get().entry(
        "javaless_codec_v1_nandroid17_5frect_nandroid_2egraphics_2eRect_read_value"));
    const auto write = reinterpret_cast<WriteEntry>(loaded->get().entry(
        "javaless_codec_v1_nandroid17_5frect_nandroid_2egraphics_2eRect_write_value"));
    if (!read || !write)
        return std::unexpected(CodecModuleError{CodecModuleErrorCode::missing_symbol(),
            "install Rect codec", "generated Rect read/write entries are required"});
    module.module = std::move(*loaded);
    module.read = read;
    module.write = write;
    installed.store(&module, std::memory_order_release);
    return {};
}

std::expected<RectValue, CodecError> read_rect_codec(const AParcel* parcel) noexcept {
    // AParcel's read API borrows a const handle while mutating its cursor.
    // CodecCall unifies the read/write handle but does not own the Parcel.
    auto call = CodecCall::create(const_cast<AParcel*>(parcel));
    if (!call) return std::unexpected(std::move(call.error()));
    const auto* state = installed.load(std::memory_order_acquire);
    return generated_rect::nandroid_2egraphics_2eRect_read_value(
        state ? state->read : nullptr, call->get());
}

std::expected<void, CodecError> write_rect_codec(AParcel* parcel, const RectValue& value) noexcept {
    auto call = CodecCall::create(parcel);
    if (!call) return std::unexpected(std::move(call.error()));
    const auto* state = installed.load(std::memory_order_acquire);
    return generated_rect::nandroid_2egraphics_2eRect_write_value(
        state ? state->write : nullptr, call->get(), value);
}

std::expected<void, CodecError> verify_rect_codec_roundtrip() noexcept {
    auto owner = sdk::os::Parcel<Android17Backend>::obtain();
    if (!owner) return std::unexpected(transport_error(owner.error(), "Rect roundtrip obtain"));
    const auto parcel = owner->get();
    constexpr RectValue expected{-17, 29, 503, 997};
    auto written = parcel.write(expected);
    if (!written) return written;
    const auto end = parcel.data_position();
    if (end <= 0 || end != parcel.data_size())
        return std::unexpected(CodecError{CodecStatus::invalid_value(),
            "Rect writer exact consumption", 0, end});
    auto seek = parcel.set_data_position(0);
    if (!seek) return std::unexpected(transport_error(seek.error(), "Rect roundtrip rewind"));
    auto decoded = parcel.read<RectValue>();
    if (!decoded) return std::unexpected(std::move(decoded.error()));
    if (decoded->f_nleft != expected.f_nleft || decoded->f_ntop != expected.f_ntop ||
        decoded->f_nright != expected.f_nright || decoded->f_nbottom != expected.f_nbottom ||
        parcel.data_position() != end)
        return std::unexpected(CodecError{CodecStatus::invalid_value(),
            "Rect roundtrip semantic value or exact consumption", 0, parcel.data_position()});
    return {};
}

WireRect ParcelReader::rect() {
    // The NDK read API presents a const handle with a mutable cursor. Borrow
    // that same incoming object; the Binder caller retains its ownership.
    const auto parcel = sdk::os::Parcel<Android17Backend>::borrow(
        backend::ndk::os::Parcel::borrow(const_cast<AParcel*>(parcel_)));
    auto value = parcel.read<RectValue>();
    if (!value) {
        const auto operation = value.error().operation();
        fail("generated Rect " + std::string{operation} + " status=" +
             std::to_string(value.error().code.diagnostic_code()));
    }
    return WireRect{value->f_nleft, value->f_ntop, value->f_nright, value->f_nbottom};
}

} // namespace detail

std::expected<RectValue, CodecError> ParcelCodec<RectValue>::read(backend::ndk::os::Parcel& parcel) noexcept {
    return detail::read_rect_codec(parcel.native_handle());
}

std::expected<void, CodecError> ParcelCodec<RectValue>::write(
    backend::ndk::os::Parcel& parcel, const RectValue& value) noexcept {
    return detail::write_rect_codec(parcel.native_handle(), value);
}

} // namespace backend::android17::os
