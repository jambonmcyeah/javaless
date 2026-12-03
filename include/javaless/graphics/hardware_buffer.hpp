#pragma once

#include <javaless/backend/hardware_buffer_types.hpp>
#include <javaless/core/error.hpp>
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

// T is the same compile-selected provider composition used by Context<T> and
// Window<T>. Every owner contains its associated backend by value; there is no
// provider object, dynamic backend dispatch, or public backend-owner accessor.
// Only eligible native identities opt into resource-facade borrowing. A backend
// with ordinary owned data keeps actual frontend T& reference storage, without
// constructing or destroying another owning implementation when it is borrowed.
template<backend::Backend T>
    requires backend::HardwareBufferProvider<T>
class [[clang::trivial_abi]] SyncFence final {
    using Implementation = typename T::HardwareBuffer::Fence;

public:
    static constexpr bool enable_resource_ref = jl::ResourceReferenceOwner<Implementation>;
    SyncFence() noexcept = default;
    explicit SyncFence(jl::borrowed<SyncFence> source) noexcept
        requires jl::ResourceReferenceOwner<Implementation>
        : backend_(source(&SyncFence::backend_)) {}
    ~SyncFence() noexcept = default;
    SyncFence(const SyncFence&) = delete;
    SyncFence& operator=(const SyncFence&) = delete;
    SyncFence(SyncFence&&) noexcept = default;
    SyncFence& operator=(SyncFence&&) noexcept = default;

    // Presence only: a nonempty fence can already be signaled.
    [[nodiscard]] [[clang::always_inline]] inline bool has_fence() const noexcept { return backend_.has_fence(); }

private:
    friend class RgbaMapping<T>;
    friend class HardwareBuffer<T>;
    explicit SyncFence(Implementation&& fence) noexcept : backend_(std::move(fence)) {}

    Implementation backend_;
};

template<backend::Backend T>
    requires backend::HardwareBufferProvider<T>
class [[clang::trivial_abi]] RgbaMapping final {
    using Implementation = typename T::HardwareBuffer::Mapping;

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
    friend class HardwareBuffer<T>;
    explicit RgbaMapping(Implementation&& mapping) noexcept : backend_(std::move(mapping)) {}
    Implementation backend_;
};

template<backend::Backend T>
    requires backend::HardwareBufferProvider<T>
class [[clang::trivial_abi]] HardwareBuffer final {
    using Implementation = typename T::HardwareBuffer;

public:
    static constexpr bool enable_resource_ref = jl::ResourceReferenceOwner<Implementation>;
    HardwareBuffer() noexcept = default;
    explicit HardwareBuffer(jl::borrowed<HardwareBuffer> source) noexcept
        requires jl::ResourceReferenceOwner<Implementation>
        : backend_(source(&HardwareBuffer::backend_)) {}
    ~HardwareBuffer() noexcept = default;
    HardwareBuffer(const HardwareBuffer&) = delete;
    HardwareBuffer& operator=(const HardwareBuffer&) = delete;
    HardwareBuffer(HardwareBuffer&&) noexcept = default;
    HardwareBuffer& operator=(HardwareBuffer&&) noexcept = default;

    [[nodiscard]] static Result<HardwareBuffer, Error<T>> allocate(
        ref<const HardwareBufferDescription<T>> description) noexcept {
        const auto native_description = semantic::map_hardware_buffer_description<
            typename Implementation::Domain>(description.get());
        auto buffer = Implementation::allocate(native_description);
        if (!buffer) {
            return std::unexpected(semantic::map_error<semantic::FrontendDomain<T>>(std::move(buffer.error())));
        }
        return HardwareBuffer{std::move(*buffer)};
    }

    [[nodiscard]] [[clang::always_inline]] inline Result<HardwareBufferDescription<T>, Error<T>> description() const noexcept {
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
        std::optional<ref<const typename Implementation::Fence>> native_fence;
        if (acquire_fence) native_fence.emplace(acquire_fence->get().backend_);
        auto mapping = backend_.lock_rgba8888(
            semantic::map_hardware_buffer_usage<typename Implementation::Domain>(usage), std::move(native_fence));
        if (!mapping) {
            return std::unexpected(semantic::map_error<semantic::FrontendDomain<T>>(std::move(mapping.error())));
        }
        return RgbaMapping<T>{std::move(*mapping)};
    }

private:
    explicit HardwareBuffer(Implementation&& buffer) noexcept : backend_(std::move(buffer)) {
        static_assert(sizeof(HardwareBuffer) == sizeof(Implementation));
    }

    Implementation backend_;
};

} // namespace jl::graphics
