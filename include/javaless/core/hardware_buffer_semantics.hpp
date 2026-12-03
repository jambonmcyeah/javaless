#pragma once

#include <javaless/core/semantic.hpp>

#include <cstdint>
#include <initializer_list>

namespace jl::semantic {

class [[clang::trivial_abi]] HardwareBufferFormat final {
public:
    [[nodiscard]] static constexpr HardwareBufferFormat rgba8_unorm() noexcept {
        return HardwareBufferFormat(Representation::rgba8_unorm);
    }
    [[clang::always_inline]] friend inline constexpr bool operator==(HardwareBufferFormat, HardwareBufferFormat) noexcept = default;

private:
    enum class Representation { rgba8_unorm };
    explicit constexpr HardwareBufferFormat(Representation value) noexcept : value_(value) {}
    Representation value_;
};

class [[clang::trivial_abi]] HardwareBufferUsageFlag final {
public:
    [[nodiscard]] static constexpr HardwareBufferUsageFlag cpu_read() noexcept { return HardwareBufferUsageFlag(Representation::cpu_read); }
    [[nodiscard]] static constexpr HardwareBufferUsageFlag cpu_write() noexcept { return HardwareBufferUsageFlag(Representation::cpu_write); }
    [[nodiscard]] static constexpr HardwareBufferUsageFlag gpu_sampled() noexcept { return HardwareBufferUsageFlag(Representation::gpu_sampled); }
    [[clang::always_inline]] friend inline constexpr bool operator==(HardwareBufferUsageFlag, HardwareBufferUsageFlag) noexcept = default;

private:
    friend class HardwareBufferUsage;
    enum class Representation { cpu_read, cpu_write, gpu_sampled, count };
    explicit constexpr HardwareBufferUsageFlag(Representation value) noexcept : value_(value) {}
    Representation value_;
};

class HardwareBufferUsage {
public:
    using Flag = HardwareBufferUsageFlag;
    constexpr HardwareBufferUsage() noexcept = default;
    constexpr HardwareBufferUsage(std::initializer_list<Flag> flags) noexcept {
        for (const auto flag : flags) set(flag);
    }
    [[nodiscard]] [[clang::always_inline]] inline constexpr bool supports(Flag flag) const noexcept {
        return (bits_ & mask(flag)) != 0;
    }
    [[clang::always_inline]] inline constexpr void set(Flag flag, bool enabled = true) noexcept {
        const auto bit = mask(flag);
        bits_ = enabled ? bits_ | bit : bits_ & ~bit;
    }
    [[clang::always_inline]] friend inline constexpr HardwareBufferUsage operator|(HardwareBufferUsage left, HardwareBufferUsage right) noexcept {
        return HardwareBufferUsage(left.bits_ | right.bits_);
    }
    [[clang::always_inline]] friend inline constexpr bool operator==(HardwareBufferUsage, HardwareBufferUsage) noexcept = default;

private:
    explicit constexpr HardwareBufferUsage(std::uint32_t bits) noexcept : bits_(bits) {}
    [[nodiscard]] [[clang::always_inline]] static inline constexpr std::uint32_t mask(Flag flag) noexcept {
        return std::uint32_t{1} << static_cast<std::uint32_t>(flag.value_);
    }
    static_assert(static_cast<std::uint32_t>(Flag::Representation::count) < 32);
    std::uint32_t bits_ = 0;
};

// Parameters are the actual types stored in the aggregate. Components may
// export this type directly with the canonical or their own compatible values.
template<class FormatValue = HardwareBufferFormat, class UsageValue = HardwareBufferUsage>
struct HardwareBufferDescription {
    using Format = FormatValue;
    using Usage = UsageValue;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t layers = 1;
    Format format = Format::rgba8_unorm();
    Usage usage{};
    // Reported row pitch in pixels; allocation ignores this output-only field.
    std::uint32_t stride_pixels = 0;
};

} // namespace jl::semantic
