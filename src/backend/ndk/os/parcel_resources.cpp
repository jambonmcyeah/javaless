#include <backend/ndk/os/parcel.hpp>

#include <android/binder_ibinder.h>
#include <android/binder_status.h>

#include <memory>
#include <unistd.h>
#include <utility>

namespace backend::ndk::os {
namespace {

[[nodiscard]] std::unexpected<Parcel::Error> failure(Parcel::ErrorCode code,
        binder_status_t status, std::int32_t position, const char* operation) noexcept {
    return std::unexpected(Parcel::Error{code, status, position, operation});
}

struct StatusDeleter final {
    void operator()(AStatus* value) const noexcept { if (value) AStatus_delete(value); }
};

} // namespace

void Parcel::Binder::release() noexcept {
    if (auto* previous = std::exchange(binder_, nullptr)) AIBinder_decStrong(previous);
}

void Parcel::FileDescriptor::release() noexcept {
    if (const int previous = std::exchange(descriptor_, -1); previous >= 0)
        static_cast<void>(::close(previous));
}

std::expected<core::owned<Parcel::Binder>, Parcel::Error> Parcel::read_binder() const noexcept {
    if (!parcel_) return failure(ErrorCode::null_parcel(), STATUS_UNEXPECTED_NULL, -1, "readStrongBinder");
    AIBinder* raw = nullptr;
    const auto status = AParcel_readStrongBinder(parcel_, &raw);
    auto owner = core::owned<Binder>::adopt(Binder::borrow(raw));
    if (status != STATUS_OK)
        return failure(ErrorCode::native_failure(), status, position(), "readStrongBinder");
    return owner;
}

std::expected<void, Parcel::Error> Parcel::write_binder(Binder binder) const noexcept {
    if (!parcel_) return failure(ErrorCode::null_parcel(), STATUS_UNEXPECTED_NULL, -1, "writeStrongBinder");
    const auto status = AParcel_writeStrongBinder(parcel_, binder.native_handle());
    if (status != STATUS_OK)
        return failure(ErrorCode::native_failure(), status, position(), "writeStrongBinder");
    return {};
}

std::expected<core::owned<Parcel::FileDescriptor>, Parcel::Error> Parcel::read_file_descriptor() const noexcept {
    if (!parcel_) return failure(ErrorCode::null_parcel(), STATUS_UNEXPECTED_NULL, -1, "readParcelFileDescriptor");
    int raw = -1;
    const auto status = AParcel_readParcelFileDescriptor(parcel_, &raw);
    auto owner = core::owned<FileDescriptor>::adopt(FileDescriptor{raw});
    if (status != STATUS_OK)
        return failure(ErrorCode::native_failure(), status, position(), "readParcelFileDescriptor");
    return owner;
}

std::expected<void, Parcel::Error> Parcel::write_file_descriptor(std::int32_t descriptor) const noexcept {
    if (!parcel_) return failure(ErrorCode::null_parcel(), STATUS_UNEXPECTED_NULL, -1, "writeParcelFileDescriptor");
    const auto status = AParcel_writeParcelFileDescriptor(parcel_, descriptor);
    if (status != STATUS_OK)
        return failure(ErrorCode::native_failure(), status, position(), "writeParcelFileDescriptor");
    return {};
}

std::expected<Parcel::StatusHeader, Parcel::Error> Parcel::read_status_header() const noexcept {
    if (!parcel_) return failure(ErrorCode::null_parcel(), STATUS_UNEXPECTED_NULL, -1, "readStatusHeader");
    AStatus* raw = nullptr;
    const auto status = AParcel_readStatusHeader(parcel_, &raw);
    const std::unique_ptr<AStatus, StatusDeleter> owner(raw);
    if (status != STATUS_OK)
        return failure(ErrorCode::native_failure(), status, position(), "readStatusHeader");
    if (!owner) return failure(ErrorCode::invalid_data(), STATUS_UNEXPECTED_NULL, position(), "null status header");
    return StatusHeader{AStatus_isOk(owner.get()), AStatus_getExceptionCode(owner.get()),
        AStatus_getServiceSpecificError(owner.get()), AStatus_getStatus(owner.get())};
}

std::expected<void, Parcel::Error> Parcel::write_no_exception() const noexcept {
    if (!parcel_) return failure(ErrorCode::null_parcel(), STATUS_UNEXPECTED_NULL, -1, "writeStatusHeader");
    const std::unique_ptr<AStatus, StatusDeleter> owner(AStatus_newOk());
    if (!owner) return failure(ErrorCode::native_failure(), STATUS_NO_MEMORY, position(), "create status header");
    const auto status = AParcel_writeStatusHeader(parcel_, owner.get());
    if (status != STATUS_OK)
        return failure(ErrorCode::native_failure(), status, position(), "writeStatusHeader");
    return {};
}

} // namespace backend::ndk::os
