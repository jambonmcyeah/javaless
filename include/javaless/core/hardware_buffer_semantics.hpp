#pragma once

#include <javaless/core/semantic.hpp>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <utility>

namespace javaless::semantic {

template<class Domain> class HardwareBufferFormat;
template<class Domain> class HardwareBufferUsageFlag;
template<class Domain> class HardwareBufferUsage;
template<class FromDomain, class ToDomain>
consteval bool hardware_buffer_codes_correspond() noexcept;
template<class ToDomain, class FromDomain>
constexpr HardwareBufferFormat<ToDomain> map_hardware_buffer_format(HardwareBufferFormat<FromDomain>) noexcept;
template<class ToDomain, class FromDomain>
constexpr HardwareBufferUsageFlag<ToDomain> map_hardware_buffer_usage_flag(HardwareBufferUsageFlag<FromDomain>) noexcept;
template<class ToDomain, class FromDomain>
constexpr HardwareBufferUsage<ToDomain> map_hardware_buffer_usage(HardwareBufferUsage<FromDomain>) noexcept;

// Closed code values are generated once for each concrete domain. Their
// private implicit representation is an implementation detail, never SDK ABI.
template<class Domain>
class [[clang::trivial_abi]] HardwareBufferFormat final {
public:
    [[nodiscard]] static consteval HardwareBufferFormat rgba8_unorm() noexcept {
        return HardwareBufferFormat{Representation::rgba8_unorm};
    }
    friend constexpr bool operator==(HardwareBufferFormat, HardwareBufferFormat) noexcept = default;

private:
    enum class Representation { rgba8_unorm, count };
    explicit constexpr HardwareBufferFormat(Representation value) noexcept : value_(value) {}
    template<class, class> friend consteval bool hardware_buffer_codes_correspond() noexcept;
    template<class ToDomain, class FromDomain>
    friend constexpr HardwareBufferFormat<ToDomain> map_hardware_buffer_format(HardwareBufferFormat<FromDomain>) noexcept;
    Representation value_;
};

template<class Domain>
class [[clang::trivial_abi]] HardwareBufferUsageFlag final {
public:
    [[nodiscard]] static consteval HardwareBufferUsageFlag cpu_read() noexcept {
        return HardwareBufferUsageFlag{Representation::cpu_read};
    }
    [[nodiscard]] static consteval HardwareBufferUsageFlag cpu_write() noexcept {
        return HardwareBufferUsageFlag{Representation::cpu_write};
    }
    [[nodiscard]] static consteval HardwareBufferUsageFlag gpu_sampled() noexcept {
        return HardwareBufferUsageFlag{Representation::gpu_sampled};
    }
    friend constexpr bool operator==(HardwareBufferUsageFlag, HardwareBufferUsageFlag) noexcept = default;

private:
    enum class Representation { cpu_read, cpu_write, gpu_sampled, count };
    explicit constexpr HardwareBufferUsageFlag(Representation value) noexcept : value_(value) {}
    friend class HardwareBufferUsage<Domain>;
    template<class, class> friend consteval bool hardware_buffer_codes_correspond() noexcept;
    template<class ToDomain, class FromDomain>
    friend constexpr HardwareBufferUsageFlag<ToDomain> map_hardware_buffer_usage_flag(HardwareBufferUsageFlag<FromDomain>) noexcept;
    Representation value_;
};

template<class Domain>
class HardwareBufferUsage {
public:
    using Flag = HardwareBufferUsageFlag<Domain>;
    constexpr HardwareBufferUsage() noexcept = default;
    constexpr HardwareBufferUsage(std::initializer_list<Flag> flags) noexcept {
        for (const auto flag : flags) set(flag);
    }
    [[nodiscard]] [[clang::always_inline]] inline constexpr bool supports(Flag flag) const noexcept {
        return (bits_ & mask(flag)) != 0;
    }
    [[clang::always_inline]] inline constexpr void set(Flag flag, bool enabled = true) noexcept {
        const auto flag_mask = mask(flag);
        bits_ = enabled ? bits_ | flag_mask : bits_ & ~flag_mask;
    }
    friend constexpr HardwareBufferUsage operator|(HardwareBufferUsage left,
                                                    HardwareBufferUsage right) noexcept {
        return HardwareBufferUsage{left.bits_ | right.bits_};
    }
    friend constexpr bool operator==(HardwareBufferUsage, HardwareBufferUsage) noexcept = default;

private:
    explicit constexpr HardwareBufferUsage(std::uint32_t bits) noexcept : bits_(bits) {}
    [[nodiscard]] [[clang::always_inline]] inline static constexpr std::uint32_t mask(Flag flag) noexcept {
        return std::uint32_t{1} << static_cast<std::uint32_t>(flag.value_);
    }
    static_assert(static_cast<std::uint32_t>(Flag::Representation::count) < 32);
    template<class ToDomain, class FromDomain>
    friend constexpr HardwareBufferUsage<ToDomain> map_hardware_buffer_usage(HardwareBufferUsage<FromDomain>) noexcept;
    std::uint32_t bits_ = 0;
};

template<class Domain>
struct HardwareBufferDescription {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t layers = 1;
    HardwareBufferFormat<Domain> format = HardwareBufferFormat<Domain>::rgba8_unorm();
    HardwareBufferUsage<Domain> usage{};
    // Reported row pitch in pixels; allocation ignores this output-only field.
    std::uint32_t stride_pixels = 0;
};

template<class FromDomain, class ToDomain>
[[nodiscard]] consteval bool hardware_buffer_codes_correspond() noexcept {
    // Proof tables name each semantic explicitly. A domain cannot disguise a
    // reordered code by publishing an unrelated members array.
    using FromFormat = HardwareBufferFormat<FromDomain>;
    using ToFormat = HardwareBufferFormat<ToDomain>;
    using FromUsage = HardwareBufferUsageFlag<FromDomain>;
    using ToUsage = HardwareBufferUsageFlag<ToDomain>;
    constexpr std::array from_formats{FromFormat::rgba8_unorm()};
    constexpr std::array to_formats{ToFormat::rgba8_unorm()};
    constexpr std::array from_usages{FromUsage::cpu_read(), FromUsage::cpu_write(), FromUsage::gpu_sampled()};
    constexpr std::array to_usages{ToUsage::cpu_read(), ToUsage::cpu_write(), ToUsage::gpu_sampled()};
    if (from_formats.size() != static_cast<std::size_t>(FromFormat::Representation::count) ||
        to_formats.size() != static_cast<std::size_t>(ToFormat::Representation::count) ||
        from_formats.size() != to_formats.size() ||
        from_usages.size() != static_cast<std::size_t>(FromUsage::Representation::count) ||
        to_usages.size() != static_cast<std::size_t>(ToUsage::Representation::count) ||
        from_usages.size() != to_usages.size()) return false;
    for (std::size_t index = 0; index < from_formats.size(); ++index) {
        if (std::to_underlying(from_formats[index].value_) != std::to_underlying(to_formats[index].value_)) return false;
    }
    for (std::size_t index = 0; index < from_usages.size(); ++index) {
        if (std::to_underlying(from_usages[index].value_) != std::to_underlying(to_usages[index].value_)) return false;
    }
    return true;
}

template<class ToDomain, class FromDomain>
[[nodiscard]] [[clang::always_inline]] inline constexpr HardwareBufferFormat<ToDomain> map_hardware_buffer_format(
    HardwareBufferFormat<FromDomain> format) noexcept {
    static_assert(hardware_buffer_codes_correspond<FromDomain, ToDomain>());
    using To = HardwareBufferFormat<ToDomain>;
    return To{static_cast<typename To::Representation>(format.value_)};
}

template<class ToDomain, class FromDomain>
[[nodiscard]] [[clang::always_inline]] inline constexpr HardwareBufferUsageFlag<ToDomain> map_hardware_buffer_usage_flag(
    HardwareBufferUsageFlag<FromDomain> flag) noexcept {
    static_assert(hardware_buffer_codes_correspond<FromDomain, ToDomain>());
    using To = HardwareBufferUsageFlag<ToDomain>;
    return To{static_cast<typename To::Representation>(flag.value_)};
}

template<class ToDomain, class FromDomain>
[[nodiscard]] [[clang::always_inline]] inline constexpr HardwareBufferUsage<ToDomain> map_hardware_buffer_usage(
    HardwareBufferUsage<FromDomain> usage) noexcept {
    static_assert(hardware_buffer_codes_correspond<FromDomain, ToDomain>());
    return HardwareBufferUsage<ToDomain>{usage.bits_};
}

template<class ToDomain, class FromDomain>
[[nodiscard]] [[clang::always_inline]] inline constexpr HardwareBufferDescription<ToDomain> map_hardware_buffer_description(
    HardwareBufferDescription<FromDomain> description) noexcept {
    return {description.width, description.height, description.layers,
            map_hardware_buffer_format<ToDomain>(description.format),
            map_hardware_buffer_usage<ToDomain>(description.usage), description.stride_pixels};
}

} // namespace javaless::semantic
