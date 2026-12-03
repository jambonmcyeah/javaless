#pragma once

#include <javaless/backend/hardware_buffer_types.hpp>
#include <javaless/core/semantic.hpp>
#include <javaless/graphics/hardware_buffer_types.hpp>

#include <optional>
#include <span>
#include <utility>

namespace jl::graphics {

template<backend::Backend T = DefaultBackend>
    requires backend::HardwareBufferProvider<T>
class SyncFence;
template<backend::Backend T = DefaultBackend>
    requires backend::HardwareBufferProvider<T>
class RgbaMapping;
template<backend::Backend T = DefaultBackend>
    requires backend::HardwareBufferProvider<T>
class HardwareBuffer;

// T is the compile-selected provider composition used by Context<T> and
// Window<T>. These are non-owning views containing their backend view by value.
// Copies do not retain resources or extend lifetimes; factories return the sole
// owned<View>. Cleanup belongs to that owner. To consume a mapping, use
// owner.detach().unlock(); invalidating a copied view cannot invalidate aliases.
template<backend::Backend T>
    requires backend::HardwareBufferProvider<T>
class [[clang::trivial_abi]] SyncFence final {
    using Implementation = typename T::HardwareBuffer::Fence;

public:
    SyncFence() noexcept = default;
    ~SyncFence() noexcept = default;
    SyncFence(const SyncFence&) noexcept = default;
    SyncFence& operator=(const SyncFence&) noexcept = default;
    SyncFence(SyncFence&&) noexcept = default;
    SyncFence& operator=(SyncFence&&) noexcept = default;
    [[clang::always_inline]] inline void release() noexcept { backend_.release(); }

    // Presence only: a nonempty fence can already be signaled.
    [[nodiscard]] [[clang::always_inline]] inline bool has_fence() const noexcept { return backend_.has_fence(); }

private:
    friend class RgbaMapping<T>;
    friend class HardwareBuffer<T>;
    explicit SyncFence(Implementation fence) noexcept : backend_(fence) {}

    Implementation backend_;
};

template<backend::Backend T>
    requires backend::HardwareBufferProvider<T>
class [[clang::trivial_abi]] RgbaMapping final {
    using Implementation = typename T::HardwareBuffer::Mapping;

public:
    RgbaMapping() noexcept = default;
    ~RgbaMapping() noexcept = default;
    RgbaMapping(const RgbaMapping&) noexcept = default;
    RgbaMapping& operator=(const RgbaMapping&) noexcept = default;
    RgbaMapping(RgbaMapping&&) noexcept = default;
    RgbaMapping& operator=(RgbaMapping&&) noexcept = default;
    [[clang::always_inline]] inline void release() noexcept { backend_.release(); }

    // The mapping retains its storage independently of the original buffer.
    // Returned spans remain valid until explicit unlock or owner cleanup.
    [[nodiscard]] [[clang::always_inline]] inline std::span<std::byte> bytes() const noexcept { return backend_.bytes(); }
    [[nodiscard]] [[clang::always_inline]] inline std::size_t stride_bytes() const noexcept { return backend_.stride_bytes(); }
    [[nodiscard]] semantic::Result<semantic::FrontendDomain<T>, owned<SyncFence<T>>> unlock() noexcept {
        auto fence = backend_.unlock();
        if (!fence) {
            return std::unexpected(semantic::map_error<semantic::FrontendDomain<T>>(std::move(fence.error())));
        }
        return owned<SyncFence<T>>::adopt(SyncFence<T>{fence->detach()});
    }

private:
    friend class HardwareBuffer<T>;
    explicit RgbaMapping(Implementation mapping) noexcept : backend_(mapping) {}
    Implementation backend_;
};

template<backend::Backend T>
    requires backend::HardwareBufferProvider<T>
class [[clang::trivial_abi]] HardwareBuffer final {
    using Implementation = typename T::HardwareBuffer;

public:
    HardwareBuffer() noexcept = default;
    ~HardwareBuffer() noexcept = default;
    HardwareBuffer(const HardwareBuffer&) noexcept = default;
    HardwareBuffer& operator=(const HardwareBuffer&) noexcept = default;
    HardwareBuffer(HardwareBuffer&&) noexcept = default;
    HardwareBuffer& operator=(HardwareBuffer&&) noexcept = default;
    [[clang::always_inline]] inline void release() noexcept { backend_.release(); }

    [[clang::always_inline]] inline void copy(HardwareBuffer& source) noexcept
        requires requires(Implementation& destination, Implementation& input) {
            { destination.copy(input) } noexcept -> std::same_as<void>;
        } {
        backend_.copy(source.backend_);
    }
    [[clang::always_inline]] inline void copy_assign(HardwareBuffer& source) noexcept
        requires requires(Implementation& destination, Implementation& input) {
            { destination.copy_assign(input) } noexcept -> std::same_as<void>;
        } {
        backend_.copy_assign(source.backend_);
    }

    [[nodiscard]] static semantic::Result<semantic::FrontendDomain<T>, owned<HardwareBuffer>> allocate(
        const HardwareBufferDescription<T>& description) noexcept {
        const auto native_description = semantic::map_hardware_buffer_description<
            typename Implementation::Domain>(description);
        auto buffer = Implementation::allocate(native_description);
        if (!buffer) {
            return std::unexpected(semantic::map_error<semantic::FrontendDomain<T>>(std::move(buffer.error())));
        }
        return owned<HardwareBuffer>::adopt(HardwareBuffer{buffer->detach()});
    }

    [[nodiscard]] [[clang::always_inline]] inline semantic::Result<semantic::FrontendDomain<T>, HardwareBufferDescription<T>> description() const noexcept {
        auto description = backend_.describe();
        if (!description) {
            return std::unexpected(semantic::map_error<semantic::FrontendDomain<T>>(std::move(description.error())));
        }
        return semantic::map_hardware_buffer_description<semantic::FrontendDomain<T>>(*description);
    }

    // Only CPU access flags are valid here; a writable mapping needs cpu_write.
    // The optional acquire fence is borrowed, never consumed by this operation.
    [[nodiscard]] semantic::Result<semantic::FrontendDomain<T>, owned<RgbaMapping<T>>> lock_rgba8888(HardwareBufferUsage<T> usage,
        std::optional<SyncFence<T>> acquire_fence = std::nullopt) const noexcept {
        std::optional<typename Implementation::Fence> native_fence;
        if (acquire_fence) native_fence.emplace(acquire_fence->backend_);
        auto mapping = backend_.lock_rgba8888(
            semantic::map_hardware_buffer_usage<typename Implementation::Domain>(usage), std::move(native_fence));
        if (!mapping) {
            return std::unexpected(semantic::map_error<semantic::FrontendDomain<T>>(std::move(mapping.error())));
        }
        return owned<RgbaMapping<T>>::adopt(RgbaMapping<T>{mapping->detach()});
    }

private:
    explicit HardwareBuffer(Implementation buffer) noexcept : backend_(buffer) {
        static_assert(sizeof(HardwareBuffer) == sizeof(Implementation));
    }

    Implementation backend_;
};

} // namespace jl::graphics
