#pragma once

#include <backend/contracts/hardware/hardware_buffer.hpp>
#include <core/semantic.hpp>
#include <core/owned.hpp>

#include <android/hardware_buffer.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>

namespace backend::ndk::hardware {

using ErrorCode = core::semantic::ErrorCode;
using Error = core::semantic::Error<ErrorCode>;
template<class T> using Result = std::expected<T, Error>;
using HardwareBufferDescription = core::semantic::HardwareBufferDescription<>;
using HardwareBufferFormat = core::semantic::HardwareBufferFormat;
using HardwareBufferUsage = core::semantic::HardwareBufferUsage;
using HardwareBufferUsageFlag = core::semantic::HardwareBufferUsageFlag;

// Borrows an Android sync-fence descriptor. A negative descriptor means that
// the work is already complete. Copying a view neither duplicates nor closes
// the descriptor; core::owned<SyncFence> is responsible for closing it exactly once.
class [[clang::trivial_abi]] SyncFence {
public:
    SyncFence() noexcept = default;
    ~SyncFence() noexcept = default;
    SyncFence(const SyncFence&) noexcept = default;
    SyncFence& operator=(const SyncFence&) noexcept = default;
    SyncFence(SyncFence&&) noexcept = default;
    SyncFence& operator=(SyncFence&&) noexcept = default;

    // Ends this reference and closes its descriptor. Use through the sole owner;
    // releasing a copied borrow does not invalidate other aliases.
    [[clang::always_inline]] inline void release() noexcept {
        const int descriptor = std::exchange(descriptor_, -1);
        if (descriptor >= 0) static_cast<void>(close(descriptor));
    }

    [[nodiscard]] static core::owned<SyncFence> adopt(int owned_descriptor) noexcept;
    [[nodiscard]] [[clang::always_inline]] inline int native_handle() const noexcept { return descriptor_; }
    [[nodiscard]] [[clang::always_inline]] inline bool has_fence() const noexcept { return descriptor_ >= 0; }
    // Transfers the descriptor to a consuming native API without closing it.
    [[nodiscard]] [[clang::always_inline]] inline int detach_native_handle() noexcept {
        return std::exchange(descriptor_, -1);
    }

private:
    explicit SyncFence(int descriptor) noexcept : descriptor_(descriptor) {}
    int descriptor_ = -1;
};

class RgbaMapping;

// Borrows one NDK hardware-buffer reference. Copying a view does not acquire
// another reference. Allocation returns its sole core::owned<HardwareBuffer> owner.
// Allocation supports the NDK's formats; the mapping API below is limited to
// single-layer RGBA8888 images, not producer windows or graphics swapchains.
class [[clang::trivial_abi]] HardwareBuffer {
public:
    using Error = backend::ndk::hardware::Error;
    using Description = HardwareBufferDescription;
    using Usage = HardwareBufferUsage;
    using Mapping = RgbaMapping;
    using Fence = SyncFence;
    HardwareBuffer() noexcept = default;
    HardwareBuffer(const HardwareBuffer&) noexcept = default;
    HardwareBuffer& operator=(const HardwareBuffer&) noexcept = default;
    HardwareBuffer(HardwareBuffer&&) noexcept = default;
    HardwareBuffer& operator=(HardwareBuffer&&) noexcept = default;
    ~HardwareBuffer() noexcept = default;
    [[clang::always_inline]] inline void release() noexcept {
        auto* buffer = std::exchange(buffer_, nullptr);
        if (buffer) AHardwareBuffer_release(buffer);
    }
    // Owning-copy hooks used by core::owned<T>. Ordinary C++ view copies stay shallow.
    // copy() receives an empty destination; assignment retains before releasing.
    [[clang::always_inline]] inline void copy(HardwareBuffer& source) noexcept {
        buffer_ = source.buffer_;
        if (buffer_) AHardwareBuffer_acquire(buffer_);
    }
    [[clang::always_inline]] inline void copy_assign(HardwareBuffer& source) noexcept {
        auto* next = source.buffer_;
        if (next) AHardwareBuffer_acquire(next);
        auto* previous = std::exchange(buffer_, next);
        if (previous) AHardwareBuffer_release(previous);
    }

    [[nodiscard]] static Result<core::owned<HardwareBuffer>> allocate(
        const AHardwareBuffer_Desc& description) noexcept;
    [[nodiscard]] static Result<core::owned<HardwareBuffer>> allocate(
        const HardwareBufferDescription& description) noexcept;
    [[nodiscard]] [[clang::always_inline]] inline AHardwareBuffer* native_handle() const noexcept { return buffer_; }
    [[nodiscard]] Result<AHardwareBuffer_Desc> description() const noexcept;
    [[nodiscard]] Result<HardwareBufferDescription> describe() const noexcept;

    // The fence is borrowed. The caller synchronizes access and must not request
    // overlapping write mappings. Only CPU flags, including write usage, are
    // accepted. The returned mapping retains its own HardwareBuffer reference.
    [[nodiscard]] Result<core::owned<RgbaMapping>> lock_rgba8888(
        std::uint64_t usage, int acquire_fence = -1) const noexcept;
    [[nodiscard]] Result<core::owned<RgbaMapping>> lock_rgba8888(HardwareBufferUsage usage,
        std::optional<SyncFence> acquire_fence = std::nullopt) const noexcept;

private:
    explicit HardwareBuffer(AHardwareBuffer* owned_buffer) noexcept;
    AHardwareBuffer* buffer_ = nullptr;
};

// Borrows one CPU mapping and its retained buffer reference. A returned
// core::owned<RgbaMapping> unlocks synchronously and releases that reference. Use
// owner.detach().unlock() to receive an asynchronous release fence instead.
// Copies do not extend the mapping lifetime; spans expire when the mapping ends.
class [[clang::trivial_abi]] RgbaMapping {
public:
    using Error = backend::ndk::hardware::Error;
    using Fence = SyncFence;
    RgbaMapping() noexcept = default;
    ~RgbaMapping() noexcept = default;
    RgbaMapping(const RgbaMapping&) noexcept = default;
    RgbaMapping& operator=(const RgbaMapping&) noexcept = default;
    RgbaMapping(RgbaMapping&&) noexcept = default;
    RgbaMapping& operator=(RgbaMapping&&) noexcept = default;
    [[clang::always_inline]] inline void release() noexcept {
        if (buffer_.native_handle()) release_mapped();
    }

    [[nodiscard]] [[clang::always_inline]] inline std::span<std::byte> bytes() const noexcept { return bytes_; }
    [[nodiscard]] [[clang::always_inline]] inline std::size_t stride_bytes() const noexcept { return stride_bytes_; }
    // Ends this mapping even if the platform reports an unlock error.
    [[nodiscard]] Result<core::owned<SyncFence>> unlock() noexcept;

private:
    friend class HardwareBuffer;
    RgbaMapping(HardwareBuffer buffer, std::span<std::byte> bytes,
                std::size_t stride_bytes) noexcept;
    void release_mapped() noexcept;

    HardwareBuffer buffer_;
    std::span<std::byte> bytes_;
    std::size_t stride_bytes_ = 0;
};

namespace detail {

[[nodiscard]] [[clang::always_inline]] inline constexpr std::uint64_t hardware_buffer_usage(HardwareBufferUsage usage) noexcept {
    std::uint64_t native = 0;
    if (usage.supports(HardwareBufferUsageFlag::cpu_read())) native |= AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
    if (usage.supports(HardwareBufferUsageFlag::cpu_write())) native |= AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN;
    if (usage.supports(HardwareBufferUsageFlag::gpu_sampled())) native |= AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;
    return native;
}

} // namespace detail

inline Result<core::owned<HardwareBuffer>> HardwareBuffer::allocate(
    const HardwareBufferDescription& description) noexcept {
    if (description.width == 0 || description.height == 0 || description.layers == 0) {
        return std::unexpected(Error{ErrorCode::invalid_argument(), "Hardware buffer dimensions must be nonzero"});
    }
    if (description.format != HardwareBufferFormat::rgba8_unorm()) {
        return std::unexpected(Error{ErrorCode::not_supported(), "Unsupported hardware buffer format"});
    }
    const auto usage = detail::hardware_buffer_usage(description.usage);
    const AHardwareBuffer_Desc native{
        .width = description.width, .height = description.height, .layers = description.layers,
        .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM, .usage = usage,
        .stride = 0, .rfu0 = 0, .rfu1 = 0,
    };
    return allocate(native);
}

inline Result<HardwareBufferDescription> HardwareBuffer::describe() const noexcept {
    auto native = description();
    if (!native) return std::unexpected(std::move(native.error()));
    if (native->format != AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM) {
        return std::unexpected(Error{ErrorCode::not_supported(), "Unsupported hardware buffer format"});
    }
    constexpr std::uint64_t supported = AHARDWAREBUFFER_USAGE_CPU_READ_MASK |
        AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;
    if ((native->usage & ~supported) != 0) {
        return std::unexpected(Error{ErrorCode::not_supported(), "Hardware buffer has unsupported usage flags"});
    }
    HardwareBufferUsage usage;
    usage.set(HardwareBufferUsageFlag::cpu_read(), (native->usage & AHARDWAREBUFFER_USAGE_CPU_READ_MASK) != 0);
    usage.set(HardwareBufferUsageFlag::cpu_write(), (native->usage & AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK) != 0);
    usage.set(HardwareBufferUsageFlag::gpu_sampled(), (native->usage & AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE) != 0);
    return HardwareBufferDescription{native->width, native->height, native->layers,
        HardwareBufferFormat::rgba8_unorm(), usage, native->stride};
}

inline Result<core::owned<RgbaMapping>> HardwareBuffer::lock_rgba8888(HardwareBufferUsage usage,
    std::optional<SyncFence> acquire_fence) const noexcept {
    const auto native_usage = detail::hardware_buffer_usage(usage);
    return lock_rgba8888(native_usage, acquire_fence ? acquire_fence->native_handle() : -1);
}

static_assert(std::is_trivially_copyable_v<HardwareBuffer>);
static_assert(std::is_trivially_copyable_v<SyncFence>);
static_assert(std::is_trivially_copyable_v<RgbaMapping>);
static_assert(sizeof(HardwareBuffer) == sizeof(AHardwareBuffer*));
static_assert(sizeof(SyncFence) == sizeof(int));
static_assert(backend::contracts::hardware::HardwareBuffer<HardwareBuffer>);

} // namespace backend::ndk::hardware
