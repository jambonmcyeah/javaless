#pragma once

#include <backend/contracts/hardware/hardware_buffer.hpp>

#include <android/hardware_buffer.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <optional>
#include <utility>

namespace backend::ndk::hardware {

// Stable NDK operations and ownership. The frontend owns configuration defaults,
// writable RGBA validation, checked span bounds, and contextual diagnostics.
struct HardwareBuffer final {
    class Buffer;
    class Mapping;
    class Fence;
    class Usage;

    class [[clang::trivial_abi]] Format final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Format rgba8_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rgbx8_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rgb8_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R8G8B8_UNORM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rgb565_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R5G6B5_UNORM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rgba16_float() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R16G16B16A16_FLOAT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rgb10_a2_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R10G10B10A2_UNORM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format blob() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_BLOB};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format depth16_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_D16_UNORM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format depth24_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_D24_UNORM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format depth24_stencil8() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_D24_UNORM_S8_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format depth32_float() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_D32_FLOAT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format depth32_float_stencil8() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_D32_FLOAT_S8_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format stencil8() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_S8_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format y8cb8cr8_420() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format ycbcr_p010() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_YCbCr_P010};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format ycbcr_p210() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_YCbCr_P210};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format r8_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R8_UNORM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format r16_uint() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R16_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rg16_uint() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R16G16_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rgba10_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R10G10B10A10_UNORM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format r12_uint() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R12_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format r14_uint() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R14_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rg12_uint() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R12G12_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rg14_uint() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R14G14_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rgba12_uint() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R12G12B12A12_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format rgba14_uint() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_R14G14B14A14_UINT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format bgr10_a2_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_B10G10R10A2_UNORM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Format bgr10_x2_unorm() noexcept {
            return Format{AHARDWAREBUFFER_FORMAT_B10G10R10X2_UNORM};
        }
        friend constexpr bool operator==(Format, Format) noexcept = default;
    private:
        friend class Buffer;
        explicit constexpr Format(std::uint32_t value) noexcept : value_(value) {}
        std::uint32_t value_;
    };

    // CPU access values are masked frequency codes, not independent flag bits.
    class [[clang::trivial_abi]] CpuAccess final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr CpuAccess none() noexcept {
            return CpuAccess{AHARDWAREBUFFER_USAGE_CPU_READ_NEVER};
        }
        [[nodiscard, clang::always_inline]] static constexpr CpuAccess rarely() noexcept {
            return CpuAccess{AHARDWAREBUFFER_USAGE_CPU_READ_RARELY};
        }
        [[nodiscard, clang::always_inline]] static constexpr CpuAccess often() noexcept {
            return CpuAccess{AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN};
        }
        friend constexpr bool operator==(CpuAccess, CpuAccess) noexcept = default;
    private:
        friend class Buffer;
        friend class Usage;
        explicit constexpr CpuAccess(std::uint64_t value) noexcept : value_(value) {}
        std::uint64_t value_;
    };

    class [[clang::trivial_abi]] UsageFlag final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag gpu_sampled() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag gpu_framebuffer() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag composer_overlay() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag protected_content() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_PROTECTED_CONTENT};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag video_encode() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VIDEO_ENCODE};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag sensor_direct_data() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_SENSOR_DIRECT_DATA};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag gpu_data_buffer() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag gpu_cube_map() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_GPU_CUBE_MAP};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag gpu_mipmap_complete() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_GPU_MIPMAP_COMPLETE};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag front_buffer() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_FRONT_BUFFER};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_0() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_0};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_1() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_1};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_2() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_2};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_3() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_3};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_4() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_4};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_5() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_5};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_6() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_6};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_7() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_7};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_8() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_8};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_9() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_9};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_10() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_10};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_11() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_11};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_12() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_12};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_13() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_13};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_14() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_14};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_15() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_15};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_16() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_16};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_17() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_17};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_18() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_18};
        }
        [[nodiscard, clang::always_inline]] static constexpr UsageFlag vendor_19() noexcept {
            return UsageFlag{AHARDWAREBUFFER_USAGE_VENDOR_19};
        }
        friend constexpr bool operator==(UsageFlag, UsageFlag) noexcept = default;
    private:
        friend class Usage;
        explicit constexpr UsageFlag(std::uint64_t value) noexcept : value_(value) {}
        std::uint64_t value_;
    };

    // Empty usage is a valid set. Native descriptions preserve unrecognized bits
    // instead of remapping them through a second portable enum vocabulary.
    class [[clang::trivial_abi]] Usage final {
    public:
        constexpr Usage() noexcept = default;
        constexpr Usage(std::initializer_list<UsageFlag> flags) noexcept {
            for (const auto flag : flags) set(flag);
        }
        [[nodiscard, clang::always_inline]] constexpr CpuAccess cpu_read() const noexcept {
            return CpuAccess{bits_ & AHARDWAREBUFFER_USAGE_CPU_READ_MASK};
        }
        [[nodiscard, clang::always_inline]] constexpr CpuAccess cpu_write() const noexcept {
            return CpuAccess{(bits_ & AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK) >> 4};
        }
        [[clang::always_inline]] constexpr void set_cpu_read(CpuAccess access) noexcept {
            bits_ = (bits_ & ~std::uint64_t{AHARDWAREBUFFER_USAGE_CPU_READ_MASK}) | access.value_;
        }
        [[clang::always_inline]] constexpr void set_cpu_write(CpuAccess access) noexcept {
            bits_ = (bits_ & ~std::uint64_t{AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK}) | (access.value_ << 4);
        }
        [[nodiscard, clang::always_inline]] constexpr bool supports(UsageFlag flag) const noexcept {
            return (bits_ & flag.value_) == flag.value_;
        }
        [[clang::always_inline]] constexpr void set(UsageFlag flag, bool enabled = true) noexcept {
            bits_ = enabled ? bits_ | flag.value_ : bits_ & ~flag.value_;
        }
        friend constexpr Usage operator|(Usage left, Usage right) noexcept {
            return Usage{left.bits_ | right.bits_};
        }
        friend constexpr bool operator==(Usage, Usage) noexcept = default;
    private:
        friend class Buffer;
        explicit constexpr Usage(std::uint64_t bits) noexcept : bits_(bits) {}
        std::uint64_t bits_ = 0;
    };

    class [[clang::trivial_abi]] Status final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Status ok() noexcept {
            return Status{0};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_argument() noexcept {
            return Status{-EINVAL};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_handle() noexcept {
            return Status{-EBADF};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status not_supported() noexcept {
            return Status{-ENOSYS};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status bad_address() noexcept {
            return Status{-EFAULT};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status overflow() noexcept {
            return Status{-EOVERFLOW};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status no_memory() noexcept {
            return Status{-ENOMEM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status permission_denied() noexcept {
            return Status{-EACCES};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status operation_not_permitted() noexcept {
            return Status{-EPERM};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status busy() noexcept {
            return Status{-EBUSY};
        }
        [[nodiscard, clang::always_inline]] static constexpr Status io_error() noexcept {
            return Status{-EIO};
        }
        [[nodiscard, clang::always_inline]] constexpr int native_code() const noexcept { return value_; }
        friend constexpr bool operator==(Status, Status) noexcept = default;
    private:
        friend class Buffer;
        friend class Mapping;
        explicit constexpr Status(int value) noexcept : value_(value) {}
        int value_;
    };

    // Native output only: no allocation defaults, no type aliases, and no
    // policy deciding which reported formats or usage bits the caller may see.
    struct Description final {
        std::uint32_t width;
        std::uint32_t height;
        std::uint32_t layers;
        Format format;
        Usage usage;
        std::uint32_t stride_pixels;
    };

    // Borrows a sync descriptor. Negative means completion is already signaled.
    // File descriptors are identities, not categorical values.
    class [[clang::trivial_abi]] Fence final {
    public:
        Fence() noexcept = default;
        [[clang::always_inline]] void release() noexcept {
            const int descriptor = std::exchange(descriptor_, -1);
            if (descriptor >= 0) static_cast<void>(close(descriptor));
        }
        [[nodiscard, clang::always_inline]] static core::owned<Fence> adopt(int descriptor) noexcept {
            return core::owned<Fence>::adopt(Fence{descriptor});
        }
        [[nodiscard, clang::always_inline]] bool has_fence() const noexcept { return descriptor_ >= 0; }
        [[nodiscard, clang::always_inline]] int native_handle() const noexcept { return descriptor_; }
        [[nodiscard, clang::always_inline]] int detach_native_handle() noexcept {
            return std::exchange(descriptor_, -1);
        }
    private:
        explicit Fence(int descriptor) noexcept : descriptor_(descriptor) {}
        int descriptor_ = -1;
    };

    // View copies borrow identity; core::owned<Buffer> retains through copy hooks.
    class [[clang::trivial_abi]] Buffer final {
    public:
        Buffer() noexcept = default;
        [[clang::always_inline]] void release() noexcept {
            auto* previous = std::exchange(buffer_, nullptr);
            if (previous) AHardwareBuffer_release(previous);
        }
        [[clang::always_inline]] void copy(Buffer& source) noexcept {
            buffer_ = source.buffer_;
            if (buffer_) AHardwareBuffer_acquire(buffer_);
        }
        [[clang::always_inline]] void copy_assign(Buffer& source) noexcept {
            auto* next = source.buffer_;
            if (next) AHardwareBuffer_acquire(next);
            auto* previous = std::exchange(buffer_, next);
            if (previous) AHardwareBuffer_release(previous);
        }
        [[nodiscard, clang::always_inline]] bool valid() const noexcept { return buffer_ != nullptr; }
        [[nodiscard, clang::always_inline]] AHardwareBuffer* native_handle() const noexcept { return buffer_; }
        [[nodiscard]] static std::expected<core::owned<Buffer>, Status> allocate(
            std::uint32_t width, std::uint32_t height, std::uint32_t layers, Format format, Usage usage) noexcept;
        [[nodiscard]] std::expected<Description, Status> description() const noexcept;
        // Native CPU lock; the frontend checks the requested image interpretation.
        // The fence is borrowed, and the returned mapping retains the buffer.
        [[nodiscard]] std::expected<core::owned<Mapping>, Status> lock(CpuAccess read,
            CpuAccess write, std::optional<Fence> acquire_fence) const noexcept;
    private:
        explicit Buffer(AHardwareBuffer* buffer) noexcept : buffer_(buffer) {}
        AHardwareBuffer* buffer_ = nullptr;
    };

    // One native lock and one retained buffer reference. No image layout or
    // span length is guessed here. Releasing blocks until native unlock ends.
    class [[clang::trivial_abi]] Mapping final {
    public:
        Mapping() noexcept = default;
        void release() noexcept;
        [[nodiscard, clang::always_inline]] bool valid() const noexcept { return buffer_.valid(); }
        [[nodiscard, clang::always_inline]] void* address() const noexcept { return address_; }
        // Consumes the lock even on error; any returned fence is owned/closed.
        [[nodiscard]] std::expected<core::owned<Fence>, Status> unlock() noexcept;
    private:
        friend class Buffer;
        Mapping(Buffer buffer, void* address) noexcept : buffer_(buffer), address_(address) {}
        Buffer buffer_;
        void* address_ = nullptr;
    };
};

static_assert(backend::contracts::hardware::HardwareBuffer::Component<HardwareBuffer>);
static_assert(sizeof(HardwareBuffer::Buffer) == sizeof(AHardwareBuffer*));
static_assert(sizeof(HardwareBuffer::Fence) == sizeof(int));

} // namespace backend::ndk::hardware
