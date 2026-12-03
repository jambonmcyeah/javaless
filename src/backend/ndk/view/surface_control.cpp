#include <backend/ndk/view/surface_control.hpp>

#include <android/surface_control.h>

#include <memory>
#include <utility>

namespace backend::ndk::view {

void SurfaceControl::release() noexcept {
    if (auto* previous = std::exchange(surface_, nullptr)) ASurfaceControl_release(previous);
}

std::expected<void, SurfaceControl::Error> SurfaceControl::present(
        hardware::HardwareBuffer::Buffer buffer, core::owned<hardware::HardwareBuffer::Fence> fence,
        core::semantic::Extent extent, std::int32_t z_order, Visibility visibility,
        Transparency transparency) const noexcept {
    if (!surface_ || !buffer.valid()) {
        return std::unexpected(Error{Status::invalid_state(), 0, "Surface or buffer is empty"});
    }
    if (extent.width <= 0 || extent.height <= 0) {
        return std::unexpected(Error{Status::invalid_argument(), 0, "Surface geometry must be positive"});
    }
    using Transaction = std::unique_ptr<ASurfaceTransaction, decltype(&ASurfaceTransaction_delete)>;
    Transaction transaction{ASurfaceTransaction_create(), &ASurfaceTransaction_delete};
    if (!transaction) {
        return std::unexpected(Error{Status::no_memory(), 0, "Could not allocate surface transaction"});
    }
    ASurfaceTransaction_setBuffer(transaction.get(), surface_, buffer.native_handle(),
                                  fence.detach().detach_native_handle());
    // The transaction now owns the fence and retains the submitted buffer.
    const ARect bounds{0, 0, extent.width, extent.height};
    ASurfaceTransaction_setGeometry(transaction.get(), surface_, bounds, bounds, 0);
    ASurfaceTransaction_setVisibility(transaction.get(), surface_, visibility == Visibility::visible()
        ? ASURFACE_TRANSACTION_VISIBILITY_SHOW : ASURFACE_TRANSACTION_VISIBILITY_HIDE);
    ASurfaceTransaction_setZOrder(transaction.get(), surface_, z_order);
    ASurfaceTransaction_setBufferTransparency(transaction.get(), surface_, transparency == Transparency::opaque()
        ? ASURFACE_TRANSACTION_TRANSPARENCY_OPAQUE : ASURFACE_TRANSACTION_TRANSPARENCY_TRANSLUCENT);
    ASurfaceTransaction_apply(transaction.get());
    return {};
}

} // namespace backend::ndk::view
