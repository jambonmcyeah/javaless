#pragma once

// Host substitute for exactly the stable declarations used by the wrapper.
// Genuine NDK compilation separately verifies these function signatures.
#include <android/hardware_buffer.h>
#include <cstdint>

struct ASurfaceControl;
struct ASurfaceTransaction;
struct ARect { std::int32_t left; std::int32_t top; std::int32_t right; std::int32_t bottom; };
enum ASurfaceTransactionVisibility : std::int8_t {
    ASURFACE_TRANSACTION_VISIBILITY_HIDE = 0,
    ASURFACE_TRANSACTION_VISIBILITY_SHOW = 1,
};
enum ASurfaceTransactionTransparency : std::int8_t {
    ASURFACE_TRANSACTION_TRANSPARENCY_TRANSPARENT = 0,
    ASURFACE_TRANSACTION_TRANSPARENCY_TRANSLUCENT = 1,
    ASURFACE_TRANSACTION_TRANSPARENCY_OPAQUE = 2,
};

extern "C" {
void ASurfaceControl_release(ASurfaceControl*) noexcept;
ASurfaceTransaction* ASurfaceTransaction_create() noexcept;
void ASurfaceTransaction_delete(ASurfaceTransaction*) noexcept;
void ASurfaceTransaction_apply(ASurfaceTransaction*) noexcept;
void ASurfaceTransaction_setBuffer(ASurfaceTransaction*, ASurfaceControl*, AHardwareBuffer*, int) noexcept;
void ASurfaceTransaction_setGeometry(ASurfaceTransaction*, ASurfaceControl*, const ARect&, const ARect&, std::int32_t) noexcept;
void ASurfaceTransaction_setVisibility(ASurfaceTransaction*, ASurfaceControl*, ASurfaceTransactionVisibility) noexcept;
void ASurfaceTransaction_setZOrder(ASurfaceTransaction*, ASurfaceControl*, std::int32_t) noexcept;
void ASurfaceTransaction_setBufferTransparency(ASurfaceTransaction*, ASurfaceControl*, ASurfaceTransactionTransparency) noexcept;
}
