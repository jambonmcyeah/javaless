#pragma once

#include <javaless/core/result.hpp>
#include <javaless/core/ref.hpp>

#include <android/hardware_buffer.h>

#include <cstddef>
#include <cstdint>
#include <span>

namespace javaless::ndk {

// Owns an Android sync-fence descriptor. A negative handle means that the work
// is already complete. release() transfers ownership to a consuming NDK API.
class SyncFence {
public:
    SyncFence() noexcept = default;
    ~SyncFence() noexcept;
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

class RgbaMapping;

// Owns one NDK hardware-buffer reference. native_handle() borrows that reference.
// Allocation supports the NDK's formats; the mapping API below is limited to
// single-layer RGBA8888 images, not producer windows or graphics swapchains.
class HardwareBuffer {
public:
    HardwareBuffer() noexcept = default;
    HardwareBuffer(const HardwareBuffer&) = delete;
    HardwareBuffer& operator=(const HardwareBuffer&) = delete;
    HardwareBuffer(HardwareBuffer&& other) noexcept;
    HardwareBuffer& operator=(HardwareBuffer&& other) noexcept;
    ~HardwareBuffer() noexcept;

    [[nodiscard]] static Result<HardwareBuffer> allocate(
        const AHardwareBuffer_Desc& description) noexcept;
    [[nodiscard]] AHardwareBuffer* native_handle() const noexcept { return buffer_; }
    [[nodiscard]] Result<AHardwareBuffer_Desc> description() const noexcept;

    // The fence is borrowed. The caller synchronizes access and must not request
    // overlapping write mappings. Only CPU flags, including write usage, are
    // accepted. The returned mapping retains its own HardwareBuffer reference.
    [[nodiscard]] Result<RgbaMapping> lock_rgba8888(
        std::uint64_t usage, int acquire_fence = -1) const noexcept;

private:
    template <class> friend class javaless::ref;
    explicit HardwareBuffer(AHardwareBuffer* owned_buffer) noexcept;
    HardwareBuffer(javaless::detail::BorrowedReferenceTag,
                   const HardwareBuffer& owner) noexcept : buffer_(owner.buffer_) {}
    AHardwareBuffer* buffer_ = nullptr;
};

// Owns one CPU mapping and a retained buffer reference. The buffer may outlive
// its original HardwareBuffer owner. Destruction unlocks synchronously; use
// unlock() to obtain an asynchronous release fence instead. Spans are borrowed
// until unlock(), destruction, or move assignment. They must never be retained
// by an application callback beyond that callback's frame.
class RgbaMapping {
public:
    ~RgbaMapping() noexcept;
    RgbaMapping(const RgbaMapping&) = delete;
    RgbaMapping& operator=(const RgbaMapping&) = delete;
    RgbaMapping(RgbaMapping&& other) noexcept;
    RgbaMapping& operator=(RgbaMapping&& other) noexcept;

    [[nodiscard]] std::span<std::byte> bytes() const noexcept { return bytes_; }
    [[nodiscard]] std::size_t stride_bytes() const noexcept { return stride_bytes_; }
    // Ends this mapping even if the platform reports an unlock error.
    [[nodiscard]] Result<SyncFence> unlock() noexcept;

private:
    friend class HardwareBuffer;
    RgbaMapping(HardwareBuffer buffer, std::span<std::byte> bytes,
                std::size_t stride_bytes) noexcept;
    void reset() noexcept;

    HardwareBuffer buffer_;
    std::span<std::byte> bytes_;
    std::size_t stride_bytes_ = 0;
};

} // namespace javaless::ndk
