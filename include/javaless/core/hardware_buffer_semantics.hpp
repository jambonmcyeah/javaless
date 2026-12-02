#pragma once

#include <javaless/core/semantic.hpp>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <utility>

namespace javaless::semantic {

// One semantic definition, instantiated separately for each concrete domain.
// Implicit ordinals and the flag representation are internal, not an SDK ABI.
template<class Domain>
struct HardwareBufferCodes {
    enum class Format { rgba8_unorm, count };
    enum class Usage { cpu_read, cpu_write, gpu_sampled, count };
};

template<class Domain>
using HardwareBufferFormat = typename HardwareBufferCodes<Domain>::Format;
template<class Domain>
using HardwareBufferUsageFlag = typename HardwareBufferCodes<Domain>::Usage;

template<class Domain>
class HardwareBufferUsage {
public:
    using Flag = HardwareBufferUsageFlag<Domain>;

    constexpr HardwareBufferUsage() noexcept = default;
    constexpr HardwareBufferUsage(std::initializer_list<Flag> flags) noexcept {
        for (const auto flag : flags) set(flag);
    }

    [[nodiscard]] constexpr bool supports(Flag flag) const noexcept {
        const auto index = static_cast<std::uint32_t>(flag);
        return index < flag_count && (bits_ & (std::uint32_t{1} << index)) != 0;
    }

    constexpr void set(Flag flag, bool enabled = true) noexcept {
        const auto index = static_cast<std::uint32_t>(flag);
        if (index >= flag_count) {
            bits_ |= std::uint32_t{1} << flag_count;
            return;
        }
        const auto mask = std::uint32_t{1} << index;
        bits_ = enabled ? bits_ | mask : bits_ & ~mask;
    }

    [[nodiscard]] constexpr bool valid() const noexcept { return (bits_ & ~known_bits) == 0; }
    [[nodiscard]] constexpr std::uint32_t bits() const noexcept { return bits_; }
    [[nodiscard]] static constexpr HardwareBufferUsage from_bits(std::uint32_t bits) noexcept {
        HardwareBufferUsage value;
        value.bits_ = bits;
        return value;
    }

    friend constexpr HardwareBufferUsage operator|(HardwareBufferUsage left,
                                                    HardwareBufferUsage right) noexcept {
        return from_bits(left.bits_ | right.bits_);
    }
    friend bool operator==(HardwareBufferUsage, HardwareBufferUsage) noexcept = default;

private:
    static constexpr auto flag_count = static_cast<std::uint32_t>(Flag::count);
    static_assert(flag_count < 32);
    static constexpr auto known_bits = (std::uint32_t{1} << flag_count) - 1;
    std::uint32_t bits_ = 0;
};

template<class Domain>
struct HardwareBufferDescription {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t layers = 1;
    HardwareBufferFormat<Domain> format = HardwareBufferFormat<Domain>::rgba8_unorm;
    HardwareBufferUsage<Domain> usage{};
    // Reported row pitch in pixels; allocation ignores this output-only field.
    std::uint32_t stride_pixels = 0;
};

template<class FromDomain, class ToDomain>
[[nodiscard]] consteval bool hardware_buffer_codes_correspond() noexcept {
    // Construct proof tables from the fixed semantic names here. A specialized
    // domain cannot disguise a reordered enum by supplying a different table.
    constexpr std::array from_formats{HardwareBufferFormat<FromDomain>::rgba8_unorm};
    constexpr std::array to_formats{HardwareBufferFormat<ToDomain>::rgba8_unorm};
    constexpr std::array from_usages{HardwareBufferUsageFlag<FromDomain>::cpu_read,
        HardwareBufferUsageFlag<FromDomain>::cpu_write, HardwareBufferUsageFlag<FromDomain>::gpu_sampled};
    constexpr std::array to_usages{HardwareBufferUsageFlag<ToDomain>::cpu_read,
        HardwareBufferUsageFlag<ToDomain>::cpu_write, HardwareBufferUsageFlag<ToDomain>::gpu_sampled};
    if (from_formats.size() != static_cast<std::size_t>(HardwareBufferFormat<FromDomain>::count) ||
        to_formats.size() != static_cast<std::size_t>(HardwareBufferFormat<ToDomain>::count) ||
        from_formats.size() != to_formats.size() ||
        from_usages.size() != static_cast<std::size_t>(HardwareBufferUsageFlag<FromDomain>::count) ||
        to_usages.size() != static_cast<std::size_t>(HardwareBufferUsageFlag<ToDomain>::count) ||
        from_usages.size() != to_usages.size()) return false;
    for (std::size_t index = 0; index < from_formats.size(); ++index) {
        if (std::to_underlying(from_formats[index]) != std::to_underlying(to_formats[index])) return false;
    }
    for (std::size_t index = 0; index < from_usages.size(); ++index) {
        if (std::to_underlying(from_usages[index]) != std::to_underlying(to_usages[index])) return false;
    }
    return true;
}

template<class ToDomain, class FromDomain>
[[nodiscard]] constexpr HardwareBufferUsage<ToDomain> map_hardware_buffer_usage(
    HardwareBufferUsage<FromDomain> usage) noexcept {
    static_assert(hardware_buffer_codes_correspond<FromDomain, ToDomain>());
    return HardwareBufferUsage<ToDomain>::from_bits(usage.bits());
}

template<class ToDomain, class FromDomain>
[[nodiscard]] constexpr HardwareBufferDescription<ToDomain> map_hardware_buffer_description(
    HardwareBufferDescription<FromDomain> description) noexcept {
    static_assert(hardware_buffer_codes_correspond<FromDomain, ToDomain>());
    return {description.width, description.height, description.layers,
            static_cast<HardwareBufferFormat<ToDomain>>(description.format),
            map_hardware_buffer_usage<ToDomain>(description.usage), description.stride_pixels};
}

} // namespace javaless::semantic
