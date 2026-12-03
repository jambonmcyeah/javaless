#pragma once

#include <backend/contracts/value_types.hpp>
#include <core/hardware_buffer_semantics.hpp>
#include <core/owned.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

namespace backend::contracts::hardware {

template<class Format>
concept HardwareBufferFormat = ClosedCode<Format> && requires {
    { Format::rgba8_unorm() } noexcept -> std::same_as<Format>;
};

template<class Flag>
concept HardwareBufferUsageFlag = ClosedCode<Flag> && requires {
    { Flag::cpu_read() } noexcept -> std::same_as<Flag>;
    { Flag::cpu_write() } noexcept -> std::same_as<Flag>;
    { Flag::gpu_sampled() } noexcept -> std::same_as<Flag>;
};

template<class Usage>
concept HardwareBufferUsage = std::is_nothrow_default_constructible_v<Usage> &&
    requires { typename Usage::Flag; requires HardwareBufferUsageFlag<typename Usage::Flag>; } &&
    std::is_nothrow_constructible_v<Usage, std::initializer_list<typename Usage::Flag>> &&
    requires(Usage& usage, const Usage& constant, typename Usage::Flag flag) {
        { constant.supports(flag) } noexcept -> std::same_as<bool>;
        { usage.set(flag, true) } noexcept -> std::same_as<void>;
        { constant | constant } noexcept -> std::same_as<Usage>;
    };

template<class Description>
concept HardwareBufferDescription = std::is_nothrow_default_constructible_v<Description> &&
    requires(Description& description) {
        requires HardwareBufferFormat<decltype(Description::format)>;
        requires HardwareBufferUsage<decltype(Description::usage)>;
        { description.width } -> std::same_as<std::uint32_t&>;
        { description.height } -> std::same_as<std::uint32_t&>;
        { description.layers } -> std::same_as<std::uint32_t&>;
        { description.format } -> std::same_as<decltype(Description::format)&>;
        { description.usage } -> std::same_as<decltype(Description::usage)&>;
        { description.stride_pixels } -> std::same_as<std::uint32_t&>;
    };

template<class Fence>
concept SyncFence = core::Reference<Fence> && requires(const Fence& fence) {
    { fence.has_fence() } noexcept -> std::same_as<bool>;
};

template<class Mapping>
concept RgbaMapping = core::Reference<Mapping> && requires(Mapping& mapping, const Mapping& view) {
    typename Mapping::Error;
    requires Error<typename Mapping::Error>;
    typename Mapping::Fence;
    requires SyncFence<typename Mapping::Fence>;
    { view.bytes() } noexcept -> std::same_as<std::span<std::byte>>;
    { view.stride_bytes() } noexcept -> std::same_as<std::size_t>;
    { mapping.unlock() } noexcept -> std::same_as<std::expected<core::owned<typename Mapping::Fence>, typename Mapping::Error>>;
};

template<class Buffer>
concept HardwareBuffer = core::Reference<Buffer> && requires {
    typename Buffer::Error;
    requires Error<typename Buffer::Error>;
    // Frontend validation constructs the component's exact error type using
    // its closed code, an owned diagnostic, and no native status.
    requires std::is_nothrow_constructible_v<typename Buffer::Error,
        decltype(Buffer::Error::code), std::string, int>;
    typename Buffer::Description;
    typename Buffer::Usage;
    typename Buffer::Mapping;
    typename Buffer::Fence;
    requires HardwareBufferDescription<typename Buffer::Description>;
    requires std::same_as<typename Buffer::Usage, decltype(Buffer::Description::usage)>;
    requires RgbaMapping<typename Buffer::Mapping>;
    requires std::same_as<typename Buffer::Error, typename Buffer::Mapping::Error>;
    requires std::same_as<typename Buffer::Fence, typename Buffer::Mapping::Fence>;
} && requires(const Buffer& buffer, const typename Buffer::Description& description,
              typename Buffer::Usage usage, std::optional<typename Buffer::Fence> fence) {
    { Buffer::allocate(description) } noexcept -> std::same_as<std::expected<core::owned<Buffer>, typename Buffer::Error>>;
    { buffer.describe() } noexcept -> std::same_as<std::expected<typename Buffer::Description, typename Buffer::Error>>;
    { buffer.lock_rgba8888(usage, std::move(fence)) } noexcept ->
        std::same_as<std::expected<core::owned<typename Buffer::Mapping>, typename Buffer::Error>>;
};

template<class Provider>
concept HardwareBufferProvider = requires {
    typename Provider::HardwareBuffer;
    requires HardwareBuffer<typename Provider::HardwareBuffer>;
};

} // namespace backend::contracts::hardware
