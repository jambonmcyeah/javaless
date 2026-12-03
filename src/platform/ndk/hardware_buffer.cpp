#include <javaless/backend/ndk/hardware_buffer.hpp>

#include <unistd.h>

#include <limits>
#include <string>
#include <utility>

namespace jl::backend::ndk {
namespace {

Error platform_error(std::string operation, int status) noexcept {
    return {ErrorCode::platform_error(),
            std::move(operation) + " failed: " + std::to_string(status), status};
}

} // namespace

void SyncFence::release() noexcept {
    const int descriptor = std::exchange(descriptor_, -1);
    if (descriptor >= 0) static_cast<void>(close(descriptor));
}

owned<SyncFence> SyncFence::adopt(int owned_descriptor) noexcept {
    return owned<SyncFence>::adopt(SyncFence{owned_descriptor});
}

int SyncFence::detach_native_handle() noexcept {
    return std::exchange(descriptor_, -1);
}

RgbaMapping::RgbaMapping(HardwareBuffer buffer, std::span<std::byte> bytes,
                         std::size_t stride_bytes) noexcept
    : buffer_(buffer), bytes_(bytes), stride_bytes_(stride_bytes) {}

void RgbaMapping::release() noexcept {
    auto retained_buffer = std::exchange(buffer_, {});
    bytes_ = {};
    stride_bytes_ = 0;
    if (retained_buffer.native_handle()) {
        // NDK contract: a null fence output makes unlock wait for completion.
        // Cleanup cannot report platform failures; explicit unlock can.
        static_cast<void>(AHardwareBuffer_unlock(retained_buffer.native_handle(), nullptr));
        retained_buffer.release();
    }
}

Result<owned<SyncFence>> RgbaMapping::unlock() noexcept {
    if (!buffer_.native_handle()) {
        return std::unexpected(Error{ErrorCode::invalid_state(), "Hardware buffer is not mapped"});
    }
    auto retained_buffer = owned<HardwareBuffer>::adopt(std::exchange(buffer_, {}));
    bytes_ = {};
    stride_bytes_ = 0;
    int descriptor = -1;
    const int status = AHardwareBuffer_unlock(retained_buffer->native_handle(), &descriptor);
    auto fence = SyncFence::adopt(descriptor);
    if (status != 0) {
        return std::unexpected(platform_error("AHardwareBuffer_unlock", status));
    }
    return fence;
}

HardwareBuffer::HardwareBuffer(AHardwareBuffer* buffer) noexcept : buffer_(buffer) {}

void HardwareBuffer::release() noexcept {
    auto* buffer = std::exchange(buffer_, nullptr);
    if (buffer) AHardwareBuffer_release(buffer);
}

void HardwareBuffer::copy(HardwareBuffer& source) noexcept {
    buffer_ = source.buffer_;
    if (buffer_) AHardwareBuffer_acquire(buffer_);
}

void HardwareBuffer::copy_assign(HardwareBuffer& source) noexcept {
    auto* next = source.buffer_;
    if (next) AHardwareBuffer_acquire(next);
    release();
    buffer_ = next;
}

Result<owned<HardwareBuffer>> HardwareBuffer::allocate(const AHardwareBuffer_Desc& description) noexcept {
    AHardwareBuffer* pointer = nullptr;
    const int status = AHardwareBuffer_allocate(&description, &pointer);
    auto buffer = owned<HardwareBuffer>::adopt(HardwareBuffer{pointer});
    if (status != 0) {
        return std::unexpected(platform_error("AHardwareBuffer_allocate", status));
    }
    if (!buffer->native_handle()) {
        return std::unexpected(Error{ErrorCode::platform_error(),
                                     "AHardwareBuffer_allocate returned a null buffer"});
    }
    return buffer;
}

Result<AHardwareBuffer_Desc> HardwareBuffer::description() const noexcept {
    if (!buffer_) {
        return std::unexpected(Error{ErrorCode::invalid_state(), "Hardware buffer is empty"});
    }
    AHardwareBuffer_Desc result{};
    AHardwareBuffer_describe(buffer_, &result);
    return result;
}

Result<owned<RgbaMapping>> HardwareBuffer::lock_rgba8888(std::uint64_t usage, int acquire_fence) const noexcept {
    auto descriptor = description();
    if (!descriptor) {
        return std::unexpected(descriptor.error());
    }
    if (descriptor->layers != 1 || descriptor->format != AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM) {
        return std::unexpected(Error{ErrorCode::not_supported(),
                                     "RGBA mapping requires a single-layer RGBA8888 buffer"});
    }
    constexpr std::uint64_t cpu_usage = AHARDWAREBUFFER_USAGE_CPU_READ_MASK |
                                       AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK;
    if ((usage & ~cpu_usage) != 0 || (usage & AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK) == 0) {
        return std::unexpected(Error{ErrorCode::invalid_argument(),
                                     "Writable RGBA mapping requires CPU write usage and only CPU flags"});
    }
    constexpr std::size_t pixel_bytes = 4;
    const auto max_size = std::numeric_limits<std::size_t>::max();
    const auto stride_pixels = static_cast<std::size_t>(descriptor->stride);
    if (descriptor->width == 0 || descriptor->height == 0 ||
        descriptor->stride < descriptor->width || stride_pixels > max_size / pixel_bytes) {
        return std::unexpected(Error{ErrorCode::platform_error(), "Invalid hardware buffer dimensions"});
    }
    const auto stride_bytes = stride_pixels * pixel_bytes;
    if (descriptor->height > max_size / stride_bytes) {
        return std::unexpected(Error{ErrorCode::platform_error(), "Hardware buffer mapping is too large"});
    }
    AHardwareBuffer_acquire(buffer_);
    auto retained_buffer = owned<HardwareBuffer>::adopt(*this);
    void* address = nullptr;
    const int status = AHardwareBuffer_lock(buffer_, usage, acquire_fence, nullptr, &address);
    if (status != 0) {
        return std::unexpected(platform_error("AHardwareBuffer_lock", status));
    }
    if (!address) {
        static_cast<void>(AHardwareBuffer_unlock(buffer_, nullptr));
        return std::unexpected(Error{ErrorCode::platform_error(),
                                     "AHardwareBuffer_lock returned a null mapping"});
    }
    return owned<RgbaMapping>::adopt(RgbaMapping{retained_buffer.detach(),
                       {static_cast<std::byte*>(address), stride_bytes * descriptor->height},
                       stride_bytes});
}

// Ownership and fence semantics follow the stable NDK contract:
// https://developer.android.com/ndk/reference/group/a-hardware-buffer

} // namespace jl::backend::ndk
