#pragma once

// Host-test substitute for the stable NDK functions used by the C++ owner.
// The test supplies reference-counted buffers and real owned file descriptors.
#include <cstdint>

struct AHardwareBuffer;
struct ARect;

struct AHardwareBuffer_Desc {
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t layers;
    std::uint32_t format;
    std::uint64_t usage;
    std::uint32_t stride;
    std::uint32_t rfu0;
    std::uint64_t rfu1;
};

inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM = 1;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM = 2;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R8G8B8_UNORM = 3;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R5G6B5_UNORM = 4;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R16G16B16A16_FLOAT = 0x16;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R10G10B10A2_UNORM = 0x2b;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_BLOB = 0x21;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_D16_UNORM = 0x30;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_D24_UNORM = 0x31;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_D24_UNORM_S8_UINT = 0x32;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_D32_FLOAT = 0x33;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_D32_FLOAT_S8_UINT = 0x34;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_S8_UINT = 0x35;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420 = 0x23;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_YCbCr_P010 = 0x36;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_YCbCr_P210 = 0x3c;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R8_UNORM = 0x38;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R16_UINT = 0x39;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R16G16_UINT = 0x3a;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R10G10B10A10_UNORM = 0x3b;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R12_UINT = 0x3d;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R14_UINT = 0x3e;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R12G12_UINT = 0x3f;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R14G14_UINT = 0x40;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R12G12B12A12_UINT = 0x41;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_R14G14B14A14_UINT = 0x42;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_B10G10R10A2_UNORM = 0x43;
inline constexpr std::uint32_t AHARDWAREBUFFER_FORMAT_B10G10R10X2_UNORM = 0x44;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_READ_NEVER = 0UL;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_READ_RARELY = 2UL;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN = 3UL;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_READ_MASK = 0xFUL;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_WRITE_NEVER = 0UL << 4;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_WRITE_RARELY = 2UL << 4;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN = 3UL << 4;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK = 0xFUL << 4;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE = 1UL << 8;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER = 1UL << 9;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT = AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY = 1ULL << 11;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_PROTECTED_CONTENT = 1UL << 14;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VIDEO_ENCODE = 1UL << 16;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_SENSOR_DIRECT_DATA = 1UL << 23;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER = 1UL << 24;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_GPU_CUBE_MAP = 1UL << 25;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_GPU_MIPMAP_COMPLETE = 1UL << 26;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_FRONT_BUFFER = 1ULL << 32;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_0 = 1ULL << 28;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_1 = 1ULL << 29;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_2 = 1ULL << 30;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_3 = 1ULL << 31;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_4 = 1ULL << 48;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_5 = 1ULL << 49;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_6 = 1ULL << 50;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_7 = 1ULL << 51;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_8 = 1ULL << 52;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_9 = 1ULL << 53;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_10 = 1ULL << 54;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_11 = 1ULL << 55;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_12 = 1ULL << 56;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_13 = 1ULL << 57;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_14 = 1ULL << 58;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_15 = 1ULL << 59;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_16 = 1ULL << 60;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_17 = 1ULL << 61;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_18 = 1ULL << 62;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_VENDOR_19 = 1ULL << 63;

extern "C" {
int AHardwareBuffer_allocate(const AHardwareBuffer_Desc*, AHardwareBuffer**) noexcept;
void AHardwareBuffer_acquire(AHardwareBuffer*) noexcept;
void AHardwareBuffer_release(AHardwareBuffer*) noexcept;
void AHardwareBuffer_describe(const AHardwareBuffer*, AHardwareBuffer_Desc*) noexcept;
int AHardwareBuffer_lock(AHardwareBuffer*, std::uint64_t, std::int32_t, const ARect*, void**) noexcept;
int AHardwareBuffer_unlock(AHardwareBuffer*, std::int32_t*) noexcept;
}
