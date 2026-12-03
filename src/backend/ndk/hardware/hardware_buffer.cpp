#include <backend/ndk/hardware/hardware_buffer.hpp>

namespace backend::ndk::hardware {

void HardwareBuffer::Mapping::release() noexcept {
    auto retained = std::exchange(buffer_, {});
    address_ = nullptr;
    if (retained.valid()) {
        // NDK contract: null fence output waits for completion. Cleanup cannot
        // report a failure; explicit unlock preserves the exact native status.
        static_cast<void>(AHardwareBuffer_unlock(retained.native_handle(), nullptr));
        retained.release();
    }
}

std::expected<core::owned<HardwareBuffer::Fence>, HardwareBuffer::Status>
HardwareBuffer::Mapping::unlock() noexcept {
    if (!buffer_.valid()) return std::unexpected(Status::invalid_handle());
    auto retained = core::owned<Buffer>::adopt(std::exchange(buffer_, {}));
    address_ = nullptr;
    int descriptor = -1;
    const auto status = Status{AHardwareBuffer_unlock(retained->native_handle(), &descriptor)};
    auto fence = Fence::adopt(descriptor);
    if (status != Status::ok()) return std::unexpected(status);
    return fence;
}

std::expected<core::owned<HardwareBuffer::Buffer>, HardwareBuffer::Status>
HardwareBuffer::Buffer::allocate(std::uint32_t width, std::uint32_t height, std::uint32_t layers,
                                Format format, Usage usage) noexcept {
    const AHardwareBuffer_Desc description{
        .width = width, .height = height, .layers = layers, .format = format.value_,
        .usage = usage.bits_, .stride = 0, .rfu0 = 0, .rfu1 = 0,
    };
    AHardwareBuffer* pointer = nullptr;
    const auto status = Status{AHardwareBuffer_allocate(&description, &pointer)};
    auto buffer = core::owned<Buffer>::adopt(Buffer{pointer});
    if (status != Status::ok()) return std::unexpected(status);
    if (!buffer->valid()) return std::unexpected(Status::bad_address());
    return buffer;
}

std::expected<HardwareBuffer::Description, HardwareBuffer::Status>
HardwareBuffer::Buffer::description() const noexcept {
    if (!valid()) return std::unexpected(Status::invalid_handle());
    AHardwareBuffer_Desc value{};
    AHardwareBuffer_describe(buffer_, &value);
    return Description{value.width, value.height, value.layers, Format{value.format},
                       Usage{value.usage}, value.stride};
}

std::expected<core::owned<HardwareBuffer::Mapping>, HardwareBuffer::Status>
HardwareBuffer::Buffer::lock(CpuAccess read, CpuAccess write, std::optional<Fence> acquire_fence) const noexcept {
    if (!valid()) return std::unexpected(Status::invalid_handle());
    AHardwareBuffer_acquire(buffer_);
    auto retained = core::owned<Buffer>::adopt(*this);
    void* address = nullptr;
    const auto status = Status{AHardwareBuffer_lock(buffer_, read.value_ | (write.value_ << 4),
        acquire_fence ? acquire_fence->native_handle() : -1, nullptr, &address)};
    if (status != Status::ok()) return std::unexpected(status);
    auto mapping = core::owned<Mapping>::adopt(Mapping{retained.detach(), address});
    if (!address) return std::unexpected(Status::bad_address());
    return mapping;
}

// Stable ownership/fence contract: https://developer.android.com/ndk/reference/group/a-hardware-buffer

} // namespace backend::ndk::hardware
