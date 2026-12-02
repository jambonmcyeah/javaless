#pragma once

#include <javaless/backend/hardware_buffer_types.hpp>
#include <javaless/core/error.hpp>
#include <javaless/graphics/hardware_buffer_types.hpp>

#include <optional>
#include <span>
#include <utility>

namespace javaless::graphics {

template<backend::HardwareBufferProvider T = Backend>
class SyncFence;
template<backend::HardwareBufferProvider T = Backend>
class RgbaMapping;
template<backend::HardwareBufferProvider T = Backend>
class HardwareBuffer;

// T is the same compile-selected provider composition used by Context<T> and
// Window<T>. Every owner contains its associated backend by value; there is no
// provider object, dynamic backend dispatch, or public backend-owner accessor.
template<backend::HardwareBufferProvider T>
class [[clang::trivial_abi]] SyncFence final {
    using BackendFence = typename T::SyncFence;

public:
    SyncFence() noexcept = default;
    ~SyncFence() noexcept = default;
    SyncFence(const SyncFence&) = delete;
    SyncFence& operator=(const SyncFence&) = delete;
    SyncFence(SyncFence&&) noexcept = default;
    SyncFence& operator=(SyncFence&&) noexcept = default;

    // Presence only: a nonempty fence can already be signaled.
    [[nodiscard]] [[clang::always_inline]] inline bool has_fence() const noexcept { return backend_.has_fence(); }

private:
    template<class> friend class javaless::ref;
    template<backend::HardwareBufferProvider> friend class RgbaMapping;
    template<backend::HardwareBufferProvider> friend class HardwareBuffer;
    explicit SyncFence(BackendFence fence) noexcept : backend_(std::move(fence)) {}
    SyncFence(javaless::detail::BorrowedReferenceTag tag, const SyncFence& owner) noexcept
        : backend_(tag, owner.backend_) {
        static_assert(sizeof(SyncFence) == sizeof(BackendFence));
    }

    BackendFence backend_;
};

template<backend::HardwareBufferProvider T>
class [[clang::trivial_abi]] RgbaMapping final {
    using BackendMapping = typename T::RgbaMapping;

public:
    ~RgbaMapping() noexcept = default;
    RgbaMapping(const RgbaMapping&) = delete;
    RgbaMapping& operator=(const RgbaMapping&) = delete;
    RgbaMapping(RgbaMapping&&) noexcept = default;
    RgbaMapping& operator=(RgbaMapping&&) noexcept = default;

    // The mapping retains its storage independently of the original buffer.
    // Returned spans remain valid until unlock, destruction, or move assignment.
    [[nodiscard]] [[clang::always_inline]] inline std::span<std::byte> bytes() const noexcept { return backend_.bytes(); }
    [[nodiscard]] [[clang::always_inline]] inline std::size_t stride_bytes() const noexcept { return backend_.stride_bytes(); }
    [[nodiscard]] Result<SyncFence<T>, Error<T>> unlock() noexcept {
        auto fence = backend_.unlock();
        if (!fence) {
            return std::unexpected(semantic::map_error<semantic::FrontendDomain<T>>(std::move(fence.error())));
        }
        return SyncFence<T>{std::move(*fence)};
    }

private:
    template<backend::HardwareBufferProvider> friend class HardwareBuffer;
    explicit RgbaMapping(BackendMapping mapping) noexcept : backend_(std::move(mapping)) {}
    BackendMapping backend_;
};

template<backend::HardwareBufferProvider T>
class [[clang::trivial_abi]] HardwareBuffer final {
    using BackendBuffer = typename T::HardwareBuffer;

public:
    HardwareBuffer() noexcept = default;
    ~HardwareBuffer() noexcept = default;
    HardwareBuffer(const HardwareBuffer&) = delete;
    HardwareBuffer& operator=(const HardwareBuffer&) = delete;
    HardwareBuffer(HardwareBuffer&&) noexcept = default;
    HardwareBuffer& operator=(HardwareBuffer&&) noexcept = default;

    [[nodiscard]] static Result<HardwareBuffer, Error<T>> allocate(
        ref<const HardwareBufferDescription<T>> description) noexcept {
        const auto native_description = semantic::map_hardware_buffer_description<
            typename BackendBuffer::Domain>(description.get());
        auto buffer = BackendBuffer::allocate(native_description);
        if (!buffer) {
            return std::unexpected(semantic::map_error<semantic::FrontendDomain<T>>(std::move(buffer.error())));
        }
        return HardwareBuffer{std::move(*buffer)};
    }

    [[nodiscard]] Result<HardwareBufferDescription<T>, Error<T>> description() const noexcept {
        auto description = backend_.describe();
        if (!description) {
            return std::unexpected(semantic::map_error<semantic::FrontendDomain<T>>(std::move(description.error())));
        }
        return semantic::map_hardware_buffer_description<semantic::FrontendDomain<T>>(*description);
    }

    // Only CPU access flags are valid here; a writable mapping needs cpu_write.
    // The optional acquire fence is borrowed, never consumed by this operation.
    [[nodiscard]] Result<RgbaMapping<T>, Error<T>> lock_rgba8888(HardwareBufferUsage<T> usage,
        std::optional<ref<const SyncFence<T>>> acquire_fence = std::nullopt) const noexcept {
        std::optional<ref<const typename T::SyncFence>> native_fence;
        if (acquire_fence) native_fence.emplace(acquire_fence->get().backend_);
        auto mapping = backend_.lock_rgba8888(
            semantic::map_hardware_buffer_usage<typename BackendBuffer::Domain>(usage), std::move(native_fence));
        if (!mapping) {
            return std::unexpected(semantic::map_error<semantic::FrontendDomain<T>>(std::move(mapping.error())));
        }
        return RgbaMapping<T>{std::move(*mapping)};
    }

private:
    template<class> friend class javaless::ref;
    explicit HardwareBuffer(BackendBuffer buffer) noexcept : backend_(std::move(buffer)) {
        static_assert(sizeof(HardwareBuffer) == sizeof(BackendBuffer));
    }
    HardwareBuffer(javaless::detail::BorrowedReferenceTag tag, const HardwareBuffer& owner) noexcept
        : backend_(tag, owner.backend_) {
        static_assert(sizeof(HardwareBuffer) == sizeof(BackendBuffer));
    }

    BackendBuffer backend_;
};

} // namespace javaless::graphics

namespace javaless {

template<backend::HardwareBufferProvider T>
inline constexpr bool enable_resource_ref<graphics::SyncFence<T>> = true;
template<backend::HardwareBufferProvider T>
inline constexpr bool enable_resource_ref<graphics::HardwareBuffer<T>> = true;

} // namespace javaless
