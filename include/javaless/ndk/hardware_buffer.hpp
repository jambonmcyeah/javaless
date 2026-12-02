#pragma once

#include <javaless/backend/hardware_buffer_types.hpp>
#include <javaless/core/semantic.hpp>
#include <javaless/core/ref.hpp>

#include <android/hardware_buffer.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>

namespace javaless::graphics {
template<backend::HardwareBufferProvider> class HardwareBuffer;
template<backend::HardwareBufferProvider> class SyncFence;
} // namespace javaless::graphics

namespace javaless::ndk {
class HardwareBuffer;
class SyncFence;
} // namespace javaless::ndk

namespace javaless {
template<> inline constexpr bool enable_resource_ref<ndk::HardwareBuffer> = true;
template<> inline constexpr bool enable_resource_ref<ndk::SyncFence> = true;
} // namespace javaless

namespace javaless::ndk {

struct NdkDomain {};
using ErrorCode = semantic::ErrorCode<NdkDomain>;
using Error = semantic::Error<NdkDomain>;
template<class T> using Result = semantic::Result<NdkDomain, T>;
using HardwareBufferDescription = semantic::HardwareBufferDescription<NdkDomain>;
using HardwareBufferFormat = semantic::HardwareBufferFormat<NdkDomain>;
using HardwareBufferUsage = semantic::HardwareBufferUsage<NdkDomain>;
using HardwareBufferUsageFlag = semantic::HardwareBufferUsageFlag<NdkDomain>;

// Owns an Android sync-fence descriptor. A negative handle means that the work
// is already complete. release() transfers ownership to a consuming NDK API.
class JAVALESS_TRIVIAL_ABI SyncFence {
public:
    using Domain = NdkDomain;
    SyncFence() noexcept = default;
    ~SyncFence() noexcept;
    SyncFence(const SyncFence&) = delete;
    SyncFence& operator=(const SyncFence&) = delete;
    SyncFence(SyncFence&& other) noexcept;
    SyncFence& operator=(SyncFence&& other) noexcept;

    [[nodiscard]] static SyncFence adopt(int owned_descriptor) noexcept;
    [[nodiscard]] int native_handle() const noexcept { return descriptor_; }
    [[nodiscard]] bool has_fence() const noexcept { return descriptor_ >= 0; }
    [[nodiscard]] int release() noexcept;

private:
    template<class> friend class javaless::ref;
    template<backend::HardwareBufferProvider> friend class graphics::SyncFence;
    explicit SyncFence(int descriptor) noexcept : descriptor_(descriptor) {}
    SyncFence(javaless::detail::BorrowedReferenceTag, const SyncFence& owner) noexcept
        : descriptor_(owner.descriptor_) {}
    int descriptor_ = -1;
};

class RgbaMapping;

// Owns one NDK hardware-buffer reference. native_handle() borrows that reference.
// Allocation supports the NDK's formats; the mapping API below is limited to
// single-layer RGBA8888 images, not producer windows or graphics swapchains.
class JAVALESS_TRIVIAL_ABI HardwareBuffer {
public:
    using Domain = NdkDomain;
    using Mapping = RgbaMapping;
    using Fence = SyncFence;
    HardwareBuffer() noexcept = default;
    HardwareBuffer(const HardwareBuffer&) = delete;
    HardwareBuffer& operator=(const HardwareBuffer&) = delete;
    HardwareBuffer(HardwareBuffer&& other) noexcept;
    HardwareBuffer& operator=(HardwareBuffer&& other) noexcept;
    ~HardwareBuffer() noexcept;

    [[nodiscard]] static Result<HardwareBuffer> allocate(
        const AHardwareBuffer_Desc& description) noexcept;
    [[nodiscard]] static Result<HardwareBuffer> allocate(
        ref<const HardwareBufferDescription> description) noexcept;
    [[nodiscard]] AHardwareBuffer* native_handle() const noexcept { return buffer_; }
    [[nodiscard]] Result<AHardwareBuffer_Desc> description() const noexcept;
    [[nodiscard]] Result<HardwareBufferDescription> describe() const noexcept;

    // The fence is borrowed. The caller synchronizes access and must not request
    // overlapping write mappings. Only CPU flags, including write usage, are
    // accepted. The returned mapping retains its own HardwareBuffer reference.
    [[nodiscard]] Result<RgbaMapping> lock_rgba8888(
        std::uint64_t usage, int acquire_fence = -1) const noexcept;
    [[nodiscard]] Result<RgbaMapping> lock_rgba8888(HardwareBufferUsage usage,
        std::optional<ref<const SyncFence>> acquire_fence = std::nullopt) const noexcept;

private:
    template <class> friend class javaless::ref;
    template<backend::HardwareBufferProvider> friend class graphics::HardwareBuffer;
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
class JAVALESS_TRIVIAL_ABI RgbaMapping {
public:
    using Domain = NdkDomain;
    using Fence = SyncFence;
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

namespace detail {

[[nodiscard]] inline Result<std::uint64_t> hardware_buffer_usage(HardwareBufferUsage usage) noexcept {
    if (!usage.valid()) {
        return std::unexpected(Error{ErrorCode::invalid_argument, "Unknown hardware buffer usage"});
    }
    std::uint64_t native = 0;
    if (usage.supports(HardwareBufferUsageFlag::cpu_read)) native |= AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
    if (usage.supports(HardwareBufferUsageFlag::cpu_write)) native |= AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN;
    if (usage.supports(HardwareBufferUsageFlag::gpu_sampled)) native |= AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;
    return native;
}

} // namespace detail

inline Result<HardwareBuffer> HardwareBuffer::allocate(
    ref<const HardwareBufferDescription> description) noexcept {
    if (description->width == 0 || description->height == 0 || description->layers == 0) {
        return std::unexpected(Error{ErrorCode::invalid_argument, "Hardware buffer dimensions must be nonzero"});
    }
    if (description->format != HardwareBufferFormat::rgba8_unorm) {
        return std::unexpected(Error{ErrorCode::not_supported, "Unsupported hardware buffer format"});
    }
    auto usage = detail::hardware_buffer_usage(description->usage);
    if (!usage) return std::unexpected(std::move(usage.error()));
    const AHardwareBuffer_Desc native{
        .width = description->width, .height = description->height, .layers = description->layers,
        .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM, .usage = *usage,
        .stride = 0, .rfu0 = 0, .rfu1 = 0,
    };
    return allocate(native);
}

inline Result<HardwareBufferDescription> HardwareBuffer::describe() const noexcept {
    auto native = description();
    if (!native) return std::unexpected(std::move(native.error()));
    if (native->format != AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM) {
        return std::unexpected(Error{ErrorCode::not_supported, "Unsupported hardware buffer format"});
    }
    constexpr std::uint64_t supported = AHARDWAREBUFFER_USAGE_CPU_READ_MASK |
        AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;
    if ((native->usage & ~supported) != 0) {
        return std::unexpected(Error{ErrorCode::not_supported, "Hardware buffer has unsupported usage flags"});
    }
    HardwareBufferUsage usage;
    usage.set(HardwareBufferUsageFlag::cpu_read, (native->usage & AHARDWAREBUFFER_USAGE_CPU_READ_MASK) != 0);
    usage.set(HardwareBufferUsageFlag::cpu_write, (native->usage & AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK) != 0);
    usage.set(HardwareBufferUsageFlag::gpu_sampled, (native->usage & AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE) != 0);
    return HardwareBufferDescription{native->width, native->height, native->layers,
        HardwareBufferFormat::rgba8_unorm, usage, native->stride};
}

inline Result<RgbaMapping> HardwareBuffer::lock_rgba8888(HardwareBufferUsage usage,
    std::optional<ref<const SyncFence>> acquire_fence) const noexcept {
    auto native_usage = detail::hardware_buffer_usage(usage);
    if (!native_usage) return std::unexpected(std::move(native_usage.error()));
    return lock_rgba8888(*native_usage, acquire_fence ? acquire_fence->get().native_handle() : -1);
}

static_assert(sizeof(HardwareBuffer) == sizeof(AHardwareBuffer*));
static_assert(sizeof(SyncFence) == sizeof(int));
static_assert(backend::HardwareBufferBackend<HardwareBuffer>);

} // namespace javaless::ndk
