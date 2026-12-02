#pragma once

#include <javaless/core/hardware_buffer_semantics.hpp>
#include <javaless/core/ref.hpp>

#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
#include <type_traits>

namespace javaless::backend {

template<class Fence>
concept SyncFenceBackend = ResourceReferenceOwner<Fence> &&
    std::is_nothrow_default_constructible_v<Fence> && requires(const Fence& fence) {
        typename Fence::Domain;
        requires (!semantic::is_frontend_domain<typename Fence::Domain>);
        { fence.has_fence() } noexcept -> std::same_as<bool>;
    };

template<class Mapping>
concept RgbaMappingBackend = std::is_nothrow_move_constructible_v<Mapping> &&
    std::is_nothrow_move_assignable_v<Mapping> && std::is_nothrow_destructible_v<Mapping> &&
    !std::is_copy_constructible_v<Mapping> && requires(Mapping& mapping, const Mapping& view) {
        typename Mapping::Domain;
        typename Mapping::Fence;
        requires SyncFenceBackend<typename Mapping::Fence>;
        requires std::same_as<typename Mapping::Domain, typename Mapping::Fence::Domain>;
        { view.bytes() } noexcept -> std::same_as<std::span<std::byte>>;
        { view.stride_bytes() } noexcept -> std::same_as<std::size_t>;
        { mapping.unlock() } noexcept ->
            std::same_as<semantic::Result<typename Mapping::Domain, typename Mapping::Fence>>;
    };

template<class Buffer>
concept HardwareBufferBackend = ResourceReferenceOwner<Buffer> &&
    std::is_nothrow_default_constructible_v<Buffer> &&
    requires(const Buffer& buffer,
             ref<const semantic::HardwareBufferDescription<typename Buffer::Domain>> description,
             semantic::HardwareBufferUsage<typename Buffer::Domain> usage,
             std::optional<ref<const typename Buffer::Fence>> fence) {
        typename Buffer::Mapping;
        requires RgbaMappingBackend<typename Buffer::Mapping>;
        requires std::same_as<typename Buffer::Domain, typename Buffer::Mapping::Domain>;
        requires std::same_as<typename Buffer::Fence, typename Buffer::Mapping::Fence>;
        { Buffer::allocate(description) } noexcept -> std::same_as<semantic::Result<typename Buffer::Domain, Buffer>>;
        { buffer.describe() } noexcept ->
            std::same_as<semantic::Result<typename Buffer::Domain,
                semantic::HardwareBufferDescription<typename Buffer::Domain>>>;
        { buffer.lock_rgba8888(usage, std::move(fence)) } noexcept ->
            std::same_as<semantic::Result<typename Buffer::Domain, typename Buffer::Mapping>>;
    };

// One compile-selected provider supplies every frontend component. The provider
// is a type-level composition only; no provider object or dispatch is stored.
template<class Provider>
concept HardwareBufferProvider = requires {
    typename Provider::HardwareBuffer;
    typename Provider::RgbaMapping;
    typename Provider::SyncFence;
    requires HardwareBufferBackend<typename Provider::HardwareBuffer>;
    requires RgbaMappingBackend<typename Provider::RgbaMapping>;
    requires SyncFenceBackend<typename Provider::SyncFence>;
    requires std::same_as<typename Provider::HardwareBuffer::Mapping, typename Provider::RgbaMapping>;
    requires std::same_as<typename Provider::HardwareBuffer::Fence, typename Provider::SyncFence>;
};

} // namespace javaless::backend
