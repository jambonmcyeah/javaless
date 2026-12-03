#pragma once

#include <backend/ndk/view/surface_control.hpp>

#include <cstdint>
#include <memory>
#include <string>

struct AParcel;

namespace backend::android17::graphics::detail {

// Android 17 LP64 bridge from Java SurfaceControl parcel contents to the public
// NDK SurfaceControl and HardwareBuffer rendering APIs. No JVM is used.
// The caller consumes the outer AIDL typed-object presence marker first.
class GraphicsBridge {
public:
    GraphicsBridge();
    ~GraphicsBridge();
    GraphicsBridge(const GraphicsBridge&) = delete;
    GraphicsBridge& operator=(const GraphicsBridge&) = delete;

    bool readSurfaceControl(const AParcel* parcel, std::string* error);
    static bool discardSurfaceControl(const AParcel* parcel, std::string* error);
    bool createClientSurface(std::string* error);
    bool writeClientSurface(AParcel* parcel, std::string* error) const;
    void reset();

    // Borrows this bridge's child reference. The view and any SDK wrapper must
    // expire before reset, replacement, or destruction of the bridge.
    [[nodiscard]] backend::ndk::view::SurfaceControl surface_control() const noexcept;
    bool available() const;
    int32_t surfaceWidth() const;
    int32_t surfaceHeight() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace backend::android17::graphics::detail
