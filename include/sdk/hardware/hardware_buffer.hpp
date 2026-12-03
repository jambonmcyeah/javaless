#pragma once

#include <backend/contracts/hardware/hardware_buffer.hpp>
#include <backend/selected.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace sdk::hardware {

// A buffer view borrows identity. Configuration, image interpretation, bounded
// spans and contextual errors belong here; the component owns native values.
template<backend::contracts::hardware::HardwareBuffer::Provider T = backend::DefaultBackend>
class [[clang::trivial_abi]] HardwareBuffer final {
    using Native = typename T::HardwareBuffer;
    using Implementation = typename Native::Buffer;

public:
    struct Error final {
        typename Native::Status code;
        std::string_view operation;
        [[nodiscard, clang::always_inline]] constexpr std::string_view message() const noexcept {
            if (code == Native::Status::invalid_argument()) return "invalid hardware buffer argument";
            if (code == Native::Status::invalid_handle()) return "hardware buffer view is empty";
            if (code == Native::Status::not_supported()) return "unsupported hardware buffer operation";
            if (code == Native::Status::bad_address()) return "native hardware buffer address is invalid";
            if (code == Native::Status::overflow()) return "hardware buffer mapping is too large";
            if (code == Native::Status::no_memory()) return "hardware buffer allocation failed";
            return "native hardware buffer operation failed";
        }
    };

    struct Configuration final {
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint32_t layers = 1;
        typename Native::Format format = Native::Format::rgba8_unorm();
        typename Native::Usage usage{};
    };

    struct MappingConfiguration final {
        typename Native::CpuAccess read = Native::CpuAccess::none();
        typename Native::CpuAccess write = Native::CpuAccess::often();
    };

    class Mapping;

    class [[clang::trivial_abi]] Fence final {
    public:
        Fence() noexcept = default;
        [[clang::always_inline]] void release() noexcept { backend_.release(); }
        [[nodiscard, clang::always_inline]] bool has_fence() const noexcept { return backend_.has_fence(); }
    private:
        friend class Mapping;
        friend class HardwareBuffer;
        explicit Fence(typename Native::Fence fence) noexcept : backend_(fence) {}
        typename Native::Fence backend_;
    };

    // The span includes row padding and expires when the mapping owner unlocks
    // or releases. View copies never extend the mapping's lifetime.
    class [[clang::trivial_abi]] Mapping final {
    public:
        Mapping() noexcept = default;
        [[clang::always_inline]] void release() noexcept {
            bytes_ = {};
            stride_bytes_ = 0;
            backend_.release();
        }
        [[nodiscard, clang::always_inline]] std::span<std::byte> bytes() const noexcept { return bytes_; }
        [[nodiscard, clang::always_inline]] std::size_t stride_bytes() const noexcept { return stride_bytes_; }
        // Call on a detached owner. Unlock consumes the mapping even on error.
        [[nodiscard]] std::expected<core::owned<Fence>, Error> unlock() noexcept {
            bytes_ = {};
            stride_bytes_ = 0;
            auto result = backend_.unlock();
            if (!result) return std::unexpected(failure(result.error(), "unlock buffer"));
            return core::owned<Fence>::adopt(Fence{result->detach()});
        }
    private:
        friend class HardwareBuffer;
        Mapping(typename Native::Mapping mapping, std::span<std::byte> bytes,
                std::size_t stride_bytes) noexcept
            : backend_(mapping), bytes_(bytes), stride_bytes_(stride_bytes) {}
        typename Native::Mapping backend_;
        std::span<std::byte> bytes_;
        std::size_t stride_bytes_ = 0;
    };

    HardwareBuffer() noexcept = default;
    [[clang::always_inline]] void release() noexcept { backend_.release(); }
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return backend_.valid(); }
    [[clang::always_inline]] void copy(HardwareBuffer& source) noexcept
        requires requires(Implementation& destination, Implementation& origin) {
            { destination.copy(origin) } noexcept -> std::same_as<void>;
        } {
        backend_.copy(source.backend_);
    }
    [[clang::always_inline]] void copy_assign(HardwareBuffer& source) noexcept
        requires requires(Implementation& destination, Implementation& origin) {
            { destination.copy_assign(origin) } noexcept -> std::same_as<void>;
        } {
        backend_.copy_assign(source.backend_);
    }

    [[nodiscard]] static std::expected<core::owned<HardwareBuffer>, Error> allocate(
            const Configuration& configuration) noexcept {
        if (configuration.width == 0 || configuration.height == 0 || configuration.layers == 0)
            return std::unexpected(failure(Native::Status::invalid_argument(), "validate buffer dimensions"));
        auto result = Implementation::allocate(configuration.width, configuration.height,
            configuration.layers, configuration.format, configuration.usage);
        if (!result) return std::unexpected(failure(result.error(), "allocate buffer"));
        return core::owned<HardwareBuffer>::adopt(HardwareBuffer{result->detach()});
    }

    [[nodiscard]] std::expected<typename Native::Description, Error> description() const noexcept {
        auto result = backend_.description();
        if (!result) return std::unexpected(failure(result.error(), "describe buffer"));
        return *result;
    }

    // Writable, single-layer RGBA8888 convenience. Native allocation itself can
    // support other formats; this operation never guesses their storage layout.
    // Callers serialize write mappings and keep a borrowed acquire fence alive.
    [[nodiscard]] std::expected<core::owned<Mapping>, Error> lock_rgba8888(
            const MappingConfiguration& configuration = {},
            std::optional<Fence> acquire_fence = std::nullopt) const noexcept {
        if (!has_cpu_access(configuration.write) ||
                (configuration.read != Native::CpuAccess::none() && !has_cpu_access(configuration.read)))
            return std::unexpected(failure(Native::Status::invalid_argument(), "validate RGBA access"));
        auto description = backend_.description();
        if (!description) return std::unexpected(failure(description.error(), "describe RGBA buffer"));
        if (!has_cpu_access(description->usage.cpu_write()) ||
                (configuration.read != Native::CpuAccess::none() && !has_cpu_access(description->usage.cpu_read())))
            return std::unexpected(failure(Native::Status::invalid_argument(), "validate RGBA allocation usage"));
        if (description->layers != 1 || description->format != Native::Format::rgba8_unorm())
            return std::unexpected(failure(Native::Status::not_supported(), "lock RGBA buffer"));
        constexpr std::size_t pixel_bytes = 4;
        constexpr auto maximum = std::numeric_limits<std::size_t>::max();
        const auto stride_pixels = static_cast<std::size_t>(description->stride_pixels);
        if (description->width == 0 || description->height == 0 ||
                description->stride_pixels < description->width)
            return std::unexpected(failure(Native::Status::invalid_argument(), "validate RGBA bounds"));
        if (stride_pixels > maximum / pixel_bytes)
            return std::unexpected(failure(Native::Status::overflow(), "validate RGBA bounds"));
        const auto stride_bytes = stride_pixels * pixel_bytes;
        if (description->height > maximum / stride_bytes)
            return std::unexpected(failure(Native::Status::overflow(), "validate RGBA bounds"));
        std::optional<typename Native::Fence> fence;
        if (acquire_fence) fence = acquire_fence->backend_;
        auto result = backend_.lock(configuration.read, configuration.write, fence);
        if (!result) return std::unexpected(failure(result.error(), "lock RGBA buffer"));
        if (!result->get().valid() || result->get().address() == nullptr)
            return std::unexpected(failure(Native::Status::bad_address(), "lock RGBA buffer"));
        auto bytes = std::span<std::byte>{static_cast<std::byte*>(result->get().address()),
                                         stride_bytes * description->height};
        return core::owned<Mapping>::adopt(Mapping{result->detach(), bytes, stride_bytes});
    }

private:
    [[nodiscard, clang::always_inline]] static bool has_cpu_access(typename Native::CpuAccess access) noexcept {
        return access == Native::CpuAccess::rarely() || access == Native::CpuAccess::often();
    }
    [[nodiscard, clang::always_inline]] static Error failure(typename Native::Status code,
                                                           std::string_view operation) noexcept {
        return {code, operation};
    }
    explicit HardwareBuffer(Implementation buffer) noexcept : backend_(buffer) {
        static_assert(sizeof(HardwareBuffer) == sizeof(Implementation));
    }
    Implementation backend_;
};

} // namespace sdk::hardware
