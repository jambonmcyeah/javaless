#pragma once

#include <backend/contracts/hardware/hardware_buffer.hpp>
#include <backend/selected.hpp>

#include <expected>
#include <optional>
#include <span>
#include <utility>

namespace sdk::hardware {

template<backend::contracts::hardware::HardwareBufferProvider T = backend::DefaultBackend>
class SyncFence;
template<backend::contracts::hardware::HardwareBufferProvider T = backend::DefaultBackend>
class RgbaMapping;
template<backend::contracts::hardware::HardwareBufferProvider T = backend::DefaultBackend>
class HardwareBuffer;

// T is the compile-selected provider composition used by Context<T> and
// Window<T>. These are non-owning views containing their backend view by value.
// Copies do not retain resources or extend lifetimes; factories return the sole
// core::owned<View>. Cleanup belongs to that owner. To consume a mapping, use
// owner.detach().unlock(); invalidating a copied view cannot invalidate aliases.
template<backend::contracts::hardware::HardwareBufferProvider T>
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

template<backend::contracts::hardware::HardwareBufferProvider T>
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
    [[nodiscard]] std::expected<core::owned<SyncFence<T>>, typename T::HardwareBuffer::Error> unlock() noexcept {
        auto fence = backend_.unlock();
        if (!fence) {
            return std::unexpected(std::move(fence.error()));
        }
        return core::owned<SyncFence<T>>::adopt(SyncFence<T>{fence->detach()});
    }

private:
    friend class HardwareBuffer<T>;
    explicit RgbaMapping(Implementation mapping) noexcept : backend_(mapping) {}
    Implementation backend_;
};

template<backend::contracts::hardware::HardwareBufferProvider T>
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

    [[nodiscard]] static std::expected<core::owned<HardwareBuffer>, typename Implementation::Error> allocate(
        const typename Implementation::Description& description) noexcept {
        using Code = decltype(Implementation::Error::code);
        if (description.width == 0 || description.height == 0 || description.layers == 0) {
            return std::unexpected(typename Implementation::Error{
                Code::invalid_argument(), "Hardware buffer dimensions must be nonzero", 0});
        }
        auto buffer = Implementation::allocate(description);
        if (!buffer) {
            return std::unexpected(std::move(buffer.error()));
        }
        return core::owned<HardwareBuffer>::adopt(HardwareBuffer{buffer->detach()});
    }

    [[nodiscard]] [[clang::always_inline]] inline std::expected<typename Implementation::Description, typename Implementation::Error> description() const noexcept {
        return backend_.describe();
    }

    // Only CPU access flags are valid here; a writable mapping needs cpu_write.
    // The optional acquire fence is borrowed, never consumed by this operation.
    [[nodiscard]] std::expected<core::owned<RgbaMapping<T>>, typename Implementation::Error> lock_rgba8888(typename Implementation::Usage usage,
        std::optional<SyncFence<T>> acquire_fence = std::nullopt) const noexcept {
        using Code = decltype(Implementation::Error::code);
        using Flag = typename Implementation::Usage::Flag;
        if (!usage.supports(Flag::cpu_write()) || usage.supports(Flag::gpu_sampled())) {
            return std::unexpected(typename Implementation::Error{Code::invalid_argument(),
                "Writable RGBA mapping requires CPU write usage and only CPU flags", 0});
        }
        std::optional<typename Implementation::Fence> native_fence;
        if (acquire_fence) native_fence.emplace(acquire_fence->backend_);
        auto mapping = backend_.lock_rgba8888(
            usage, std::move(native_fence));
        if (!mapping) {
            return std::unexpected(std::move(mapping.error()));
        }
        return core::owned<RgbaMapping<T>>::adopt(RgbaMapping<T>{mapping->detach()});
    }

private:
    explicit HardwareBuffer(Implementation buffer) noexcept : backend_(buffer) {
        static_assert(sizeof(HardwareBuffer) == sizeof(Implementation));
    }

    Implementation backend_;
};

} // namespace sdk::hardware
