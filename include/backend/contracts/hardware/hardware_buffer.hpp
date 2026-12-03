#pragma once

#include <backend/contracts/value_types.hpp>
#include <core/owned.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <optional>
#include <type_traits>

namespace backend::contracts::hardware::HardwareBuffer {

// The component specification is docs/HARDWARE_BUFFERS.md. Every dependent
// type below is named by that specification; records never discover a type
// from their fields, and views do not re-export the component's value types.
template<class T>
concept Format = ClosedCode<T> && requires {
    { T::rgba8_unorm() } noexcept -> std::same_as<T>;
};

template<class T>
concept CpuAccess = ClosedCode<T> && requires {
    { T::none() } noexcept -> std::same_as<T>;
    { T::rarely() } noexcept -> std::same_as<T>;
    { T::often() } noexcept -> std::same_as<T>;
};

template<class T>
concept UsageFlag = ClosedCode<T> && requires {
    { T::gpu_sampled() } noexcept -> std::same_as<T>;
    { T::composer_overlay() } noexcept -> std::same_as<T>;
};

template<class T>
concept Status = ClosedCode<T> && requires(const T& value) {
    { T::ok() } noexcept -> std::same_as<T>;
    { T::invalid_argument() } noexcept -> std::same_as<T>;
    { T::invalid_handle() } noexcept -> std::same_as<T>;
    { T::not_supported() } noexcept -> std::same_as<T>;
    { T::bad_address() } noexcept -> std::same_as<T>;
    { T::overflow() } noexcept -> std::same_as<T>;
    { T::no_memory() } noexcept -> std::same_as<T>;
    { value.native_code() } noexcept -> std::same_as<int>;
};

template<class H>
concept Codes = requires {
    typename H::Format;
    typename H::CpuAccess;
    typename H::UsageFlag;
    typename H::Status;
    requires Format<typename H::Format>;
    requires CpuAccess<typename H::CpuAccess>;
    requires UsageFlag<typename H::UsageFlag>;
    requires Status<typename H::Status>;
};

template<class T, class H>
concept Usage = Codes<H> && std::is_nothrow_default_constructible_v<T> &&
    std::is_nothrow_copy_constructible_v<T> &&
    std::is_nothrow_constructible_v<T, std::initializer_list<typename H::UsageFlag>> &&
    requires(T& value, const T& view, typename H::UsageFlag flag, typename H::CpuAccess access) {
        { view.cpu_read() } noexcept -> std::same_as<typename H::CpuAccess>;
        { view.cpu_write() } noexcept -> std::same_as<typename H::CpuAccess>;
        { value.set_cpu_read(access) } noexcept -> std::same_as<void>;
        { value.set_cpu_write(access) } noexcept -> std::same_as<void>;
        { view.supports(flag) } noexcept -> std::same_as<bool>;
        { value.set(flag, true) } noexcept -> std::same_as<void>;
        { view | view } noexcept -> std::same_as<T>;
        { view == view } noexcept -> std::same_as<bool>;
    };

template<class H>
concept Values = Codes<H> && requires {
    typename H::Usage;
    requires Usage<typename H::Usage, H>;
};

template<class T, class H>
concept Description = Values<H> && std::is_nothrow_copy_constructible_v<T> &&
    requires(T& value) {
        { value.width } -> std::same_as<std::uint32_t&>;
        { value.height } -> std::same_as<std::uint32_t&>;
        { value.layers } -> std::same_as<std::uint32_t&>;
        { value.format } -> std::same_as<typename H::Format&>;
        { value.usage } -> std::same_as<typename H::Usage&>;
        { value.stride_pixels } -> std::same_as<std::uint32_t&>;
    };

template<class T>
concept Fence = core::Reference<T> && requires(const T& value) {
    { value.has_fence() } noexcept -> std::same_as<bool>;
};

template<class T, class H>
concept Mapping = core::Reference<T> && Codes<H> && requires {
    typename H::Fence;
    requires Fence<typename H::Fence>;
} && requires(T& mapping, const T& view) {
    { view.valid() } noexcept -> std::same_as<bool>;
    { view.address() } noexcept -> std::same_as<void*>;
    { mapping.unlock() } noexcept ->
        std::same_as<std::expected<core::owned<typename H::Fence>, typename H::Status>>;
};

template<class T, class H>
concept Buffer = core::Reference<T> && Values<H> && requires {
    typename H::Description;
    typename H::Mapping;
    typename H::Fence;
    requires Description<typename H::Description, H>;
    requires Mapping<typename H::Mapping, H>;
} && requires(const T& view, std::uint32_t width, std::uint32_t height, std::uint32_t layers,
              typename H::Format format, typename H::Usage usage,
              typename H::CpuAccess read, typename H::CpuAccess write,
              std::optional<typename H::Fence> fence) {
    { T::allocate(width, height, layers, format, usage) } noexcept ->
        std::same_as<std::expected<core::owned<T>, typename H::Status>>;
    { view.valid() } noexcept -> std::same_as<bool>;
    { view.description() } noexcept -> std::same_as<std::expected<typename H::Description, typename H::Status>>;
    { view.lock(read, write, fence) } noexcept ->
        std::same_as<std::expected<core::owned<typename H::Mapping>, typename H::Status>>;
};

template<class H>
concept Component = Values<H> && requires {
    typename H::Buffer;
    requires Buffer<typename H::Buffer, H>;
};

template<class T>
concept Provider = requires {
    typename T::HardwareBuffer;
    requires Component<typename T::HardwareBuffer>;
};

} // namespace backend::contracts::hardware::HardwareBuffer
