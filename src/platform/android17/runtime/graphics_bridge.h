#pragma once

#include "javaless/backend/android17/backend.hpp"

#include <cstdint>
#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <string>

struct AParcel;

namespace execapp {

// Backend-only view of a live NDK mapping. Integration creates the frontend
// Canvas for the duration of the application callback; no frontend type or
// owning transfer crosses this contract.
struct RgbaFrame {
    std::span<std::byte> storage;
    jl::backend::android17::Provider::Extent extent;
    std::size_t stride_bytes;
};

// Android 17 LP64 bridge from Java SurfaceControl parcel contents to the public
// NDK SurfaceControl and HardwareBuffer rendering APIs. No JVM is used.
// The caller consumes the outer AIDL typed-object presence marker first.
class GraphicsBridge {
public:
    using DrawFrame = std::function<jl::backend::android17::Provider::Status(jl::ref<RgbaFrame>)>;

    GraphicsBridge();
    ~GraphicsBridge();
    GraphicsBridge(const GraphicsBridge&) = delete;
    GraphicsBridge& operator=(const GraphicsBridge&) = delete;

    bool readSurfaceControl(const AParcel* parcel, std::string* error);
    static bool discardSurfaceControl(const AParcel* parcel, std::string* error);
    bool createClientSurface(std::string* error);
    bool writeClientSurface(AParcel* parcel, std::string* error) const;
    void reset();

    bool draw(int32_t width, int32_t height, const DrawFrame& draw_frame, std::string* error);
    bool available() const;
    int32_t surfaceWidth() const;
    int32_t surfaceHeight() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace execapp
