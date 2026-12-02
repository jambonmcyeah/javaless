#pragma once

#include <javaless/core/result.hpp>

#include <android/hardware_buffer.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace javaless::ndk {

// Owns an Android sync-fence descriptor. A negative handle means that the work
// is already complete. release() transfers ownership to a consuming NDK API.
class SyncFence {
public:
    SyncFence() noexcept = default;
    ~SyncFence();
    SyncFence(const SyncFence&) = delete;
    SyncFence& operator=(const SyncFence&) = delete;
    SyncFence(SyncFence&& other) noexcept;
    SyncFence& operator=(SyncFence&& other) noexcept;

    [[nodiscard]] static SyncFence adopt(int owned_descriptor) noexcept;
    [[nodiscard]] int native_handle() const noexcept { return descriptor_; }
    [[nodiscard]] int release() noexcept;

private:
    explicit SyncFence(int descriptor) noexcept : descriptor_(descriptor) {}
    int descriptor_ = -1;
};

namespace detail {
struct HardwareBufferDeleter {
    void operator()(AHardwareBuffer* buffer) const noexcept;
};
using HardwareBufferHandle = std::unique_ptr<AHardwareBuffer, HardwareBufferDeleter>;
} // namespace detail

// Owns one CPU mapping and a retained buffer reference. The buffer may outlive
// its original HardwareBuffer owner. Destruction unlocks synchronously; use
// unlock() to obtain an asynchronous release fence instead. Spans are borrowed
// until unlock(), destruction, or move assignment. They must never be retained
// by an application callback beyond that callback's frame.
class RgbaMapping {
public:
    ~RgbaMapping();
    RgbaMapping(const RgbaMapping&) = delete;
    RgbaMapping& operator=(const RgbaMapping&) = delete;
    RgbaMapping(RgbaMapping&& other) noexcept;
    RgbaMapping& operator=(RgbaMapping&& other) noexcept;

    [[nodiscard]] std::span<std::byte> bytes() const noexcept { return bytes_; }
    [[nodiscard]] std::size_t stride_bytes() const noexcept { return stride_bytes_; }
    // Ends this mapping even if the platform reports an unlock error.
    [[nodiscard]] Result<SyncFence> unlock();

private:
    friend class HardwareBuffer;
    RgbaMapping(detail::HardwareBufferHandle buffer, std::span<std::byte> bytes,
                std::size_t stride_bytes) noexcept;
    void reset() noexcept;

    detail::HardwareBufferHandle buffer_;
    std::span<std::byte> bytes_;
    std::size_t stride_bytes_ = 0;
};

// A move-only owner of one NDK hardware-buffer reference. native_handle() is
// borrowed. Allocation supports the NDK's formats; this initial mapping API is
// deliberately limited to single-layer RGBA8888 images. It does not represent
// a producer ANativeWindow or an EGL/Vulkan swapchain.
class HardwareBuffer {
public:
    HardwareBuffer() noexcept = default;
    HardwareBuffer(const HardwareBuffer&) = delete;
    HardwareBuffer& operator=(const HardwareBuffer&) = delete;
    HardwareBuffer(HardwareBuffer&&) noexcept = default;
    HardwareBuffer& operator=(HardwareBuffer&&) noexcept = default;
    ~HardwareBuffer() = default;

    [[nodiscard]] static Result<HardwareBuffer> allocate(const AHardwareBuffer_Desc& description);
    [[nodiscard]] AHardwareBuffer* native_handle() const noexcept { return buffer_.get(); }
    [[nodiscard]] Result<AHardwareBuffer_Desc> description() const;

    // acquire_fence is borrowed, not consumed. The caller must synchronize
    // access and must not request overlapping write mappings of one buffer.
    // This view is writable: usage must include a CPU write flag and contain
    // only the NDK's CPU read/write flags. A read-only mapping is not exposed.
    [[nodiscard]] Result<RgbaMapping> lock_rgba8888(
        std::uint64_t usage, int acquire_fence = -1) const;

private:
    explicit HardwareBuffer(detail::HardwareBufferHandle buffer) noexcept;
    detail::HardwareBufferHandle buffer_;
};

} // namespace javaless::ndk
