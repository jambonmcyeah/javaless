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
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_READ_MASK = 0xf;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN = 3;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK = 0xf0;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN = 0x30;
inline constexpr std::uint64_t AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE = 0x100;

extern "C" {
int AHardwareBuffer_allocate(const AHardwareBuffer_Desc*, AHardwareBuffer**) noexcept;
void AHardwareBuffer_acquire(AHardwareBuffer*) noexcept;
void AHardwareBuffer_release(AHardwareBuffer*) noexcept;
void AHardwareBuffer_describe(const AHardwareBuffer*, AHardwareBuffer_Desc*) noexcept;
int AHardwareBuffer_lock(AHardwareBuffer*, std::uint64_t, std::int32_t, const ARect*, void**) noexcept;
int AHardwareBuffer_unlock(AHardwareBuffer*, std::int32_t*) noexcept;
}
