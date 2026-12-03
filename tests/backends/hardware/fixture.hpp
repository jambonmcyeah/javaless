#pragma once

#include <backend/contracts/hardware/hardware_buffer.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

namespace hardware_fixture {

// A functional substitute with independent values, runtime factories and a
// two-field buffer identity. No NDK headers, native integers or extra view
// aliases are available to the frontend.
struct HardwareBuffer {
    class Buffer;
    class Mapping;
    class Fence;
    class Usage;
    inline static int status_factory_calls = 0;

    class Status final {
    public:
        [[nodiscard]] static Status ok() noexcept { return make(73); }
        [[nodiscard]] static Status invalid_argument() noexcept { return make(19); }
        [[nodiscard]] static Status invalid_handle() noexcept { return make(900); }
        [[nodiscard]] static Status not_supported() noexcept { return make(31); }
        [[nodiscard]] static Status bad_address() noexcept { return make(117); }
        [[nodiscard]] static Status overflow() noexcept { return make(99); }
        [[nodiscard]] static Status no_memory() noexcept { return make(48); }
        [[nodiscard]] static Status fixture_failure() noexcept { return make(8447); }
        [[nodiscard]] int native_code() const noexcept { return value_; }
        friend bool operator==(Status, Status) noexcept = default;
    private:
        explicit Status(int value) noexcept : value_(value) {}
        [[nodiscard]] static Status make(int value) noexcept { ++status_factory_calls; return Status{value}; }
        int value_;
    };
    class Format final {
    public:
        [[nodiscard]] static Format rgba8_unorm() noexcept { return Format{193}; }
        [[nodiscard]] static Format opaque() noexcept { return Format{5}; }
        friend bool operator==(Format, Format) noexcept = default;
    private:
        explicit Format(std::uint64_t value) noexcept : value_(value) {}
        std::uint64_t value_;
    };
    class CpuAccess final {
    public:
        [[nodiscard]] static CpuAccess none() noexcept { return CpuAccess{27}; }
        [[nodiscard]] static CpuAccess rarely() noexcept { return CpuAccess{99}; }
        [[nodiscard]] static CpuAccess often() noexcept { return CpuAccess{501}; }
        friend bool operator==(CpuAccess, CpuAccess) noexcept = default;
    private:
        explicit CpuAccess(std::uint64_t value) noexcept : value_(value) {}
        std::uint64_t value_;
    };
    class UsageFlag final {
    public:
        [[nodiscard]] static UsageFlag gpu_sampled() noexcept { return UsageFlag{1ULL << 40}; }
        [[nodiscard]] static UsageFlag composer_overlay() noexcept { return UsageFlag{1ULL << 47}; }
        friend bool operator==(UsageFlag, UsageFlag) noexcept = default;
    private:
        friend class Usage;
        explicit UsageFlag(std::uint64_t value) noexcept : value_(value) {}
        std::uint64_t value_;
    };
    class Usage final {
    public:
        Usage() noexcept = default;
        Usage(std::initializer_list<UsageFlag> flags) noexcept {
            for (const auto flag : flags) set(flag);
        }
        [[nodiscard]] CpuAccess cpu_read() const noexcept { return read_; }
        [[nodiscard]] CpuAccess cpu_write() const noexcept { return write_; }
        void set_cpu_read(CpuAccess access) noexcept { read_ = access; }
        void set_cpu_write(CpuAccess access) noexcept { write_ = access; }
        [[nodiscard]] bool supports(UsageFlag flag) const noexcept { return (bits_ & flag.value_) != 0; }
        void set(UsageFlag flag, bool enabled = true) noexcept {
            bits_ = enabled ? bits_ | flag.value_ : bits_ & ~flag.value_;
        }
        friend Usage operator|(Usage left, Usage right) noexcept {
            left.bits_ |= right.bits_;
            if (right.read_ == CpuAccess::often() || left.read_ == CpuAccess::none()) left.read_ = right.read_;
            if (right.write_ == CpuAccess::often() || left.write_ == CpuAccess::none()) left.write_ = right.write_;
            return left;
        }
        friend bool operator==(Usage, Usage) noexcept = default;
    private:
        CpuAccess read_ = CpuAccess::none();
        CpuAccess write_ = CpuAccess::none();
        std::uint64_t bits_ = 0;
    };
    struct Description {
        std::uint32_t width;
        std::uint32_t height;
        std::uint32_t layers;
        Format format;
        Usage usage;
        std::uint32_t stride_pixels;
    };
    struct Counts {
        int live_storage = 0;
        int allocations = 0;
        int locks = 0;
        int retains = 0;
        int releases = 0;
        int unmaps = 0;
        int closed_fences = 0;
        bool observed_acquire_fence = false;
        std::optional<CpuAccess> last_read;
        std::optional<CpuAccess> last_write;
        std::optional<Status> allocation_failure;
        std::optional<Status> mapping_failure;
        std::optional<Status> unlock_failure;
        std::optional<Status> description_failure;
        std::optional<Description> description_override;
        bool null_mapping = false;
    };
    static Counts counts;

private:
    struct Storage {
        explicit Storage(Description value) noexcept : description(value),
            bytes(static_cast<std::size_t>(value.width) * value.height * 4) { ++counts.live_storage; }
        ~Storage() noexcept { --counts.live_storage; }
        Storage(const Storage&) noexcept = delete;
        Storage& operator=(const Storage&) noexcept = delete;
        Description description;
        std::vector<std::byte> bytes;
        int references = 1;
        bool mapped = false;
    };
    static void release(Storage* storage) noexcept {
        if (storage) {
            ++counts.releases;
            if (--storage->references == 0) delete storage;
        }
    }

public:
    class Fence {
    public:
        Fence() noexcept = default;
        void release() noexcept {
            if (std::exchange(present_, false)) ++counts.closed_fences;
        }
        [[nodiscard]] bool has_fence() const noexcept { return present_; }
    private:
        friend class Mapping;
        explicit Fence(bool present) noexcept : present_(present) {}
        bool present_ = false;
    };
    class Mapping {
    public:
        Mapping() noexcept = default;
        void release() noexcept {
            if (auto* storage = std::exchange(storage_, nullptr)) {
                storage->mapped = false;
                ++counts.unmaps;
                HardwareBuffer::release(storage);
            }
        }
        [[nodiscard]] bool valid() const noexcept { return storage_ != nullptr; }
        [[nodiscard]] void* address() const noexcept {
            return storage_ && !counts.null_mapping ? storage_->bytes.data() : nullptr;
        }
        [[nodiscard]] std::expected<core::owned<Fence>, Status> unlock() noexcept {
            if (!storage_) return std::unexpected(Status::invalid_handle());
            release();
            if (counts.unlock_failure) return std::unexpected(*counts.unlock_failure);
            return core::owned<Fence>::adopt(Fence{true});
        }
    private:
        friend class Buffer;
        explicit Mapping(Storage* storage) noexcept : storage_(storage) {}
        Storage* storage_ = nullptr;
    };
    class Buffer {
    public:
        Buffer() noexcept = default;
        void release() noexcept {
            HardwareBuffer::release(std::exchange(storage_, nullptr));
            layout_ = 0;
        }
        [[nodiscard]] bool valid() const noexcept { return storage_ != nullptr; }
        [[nodiscard]] static std::expected<core::owned<Buffer>, Status> allocate(
                std::uint32_t width, std::uint32_t height, std::uint32_t layers, Format format, Usage usage) noexcept {
            ++counts.allocations;
            if (counts.allocation_failure) return std::unexpected(*counts.allocation_failure);
            if (width == 0 || width > 8 || height == 0 || height > 8 || layers != 1)
                return std::unexpected(Status::invalid_argument());
            return core::owned<Buffer>::adopt(Buffer{new Storage({width, height, layers, format, usage, width})});
        }
        [[nodiscard]] std::expected<Description, Status> description() const noexcept {
            if (!storage_) return std::unexpected(Status::invalid_handle());
            if (counts.description_failure) return std::unexpected(*counts.description_failure);
            if (counts.description_override) return *counts.description_override;
            return storage_->description;
        }
        [[nodiscard]] std::expected<core::owned<Mapping>, Status> lock(CpuAccess read, CpuAccess write,
                std::optional<Fence> fence) const noexcept {
            ++counts.locks;
            counts.last_read = read;
            counts.last_write = write;
            if (counts.mapping_failure) return std::unexpected(*counts.mapping_failure);
            if (!storage_ || storage_->mapped) return std::unexpected(Status::invalid_handle());
            counts.observed_acquire_fence = fence && fence->has_fence();
            storage_->mapped = true;
            ++storage_->references;
            ++counts.retains;
            return core::owned<Mapping>::adopt(Mapping{storage_});
        }
    private:
        explicit Buffer(Storage* storage) noexcept : storage_(storage), layout_(4) {}
        Storage* storage_ = nullptr;
        std::size_t layout_ = 0;
    };
};
inline HardwareBuffer::Counts HardwareBuffer::counts;
struct Provider { using HardwareBuffer = hardware_fixture::HardwareBuffer; };
static_assert(backend::contracts::hardware::HardwareBuffer::Component<HardwareBuffer>);

} // namespace hardware_fixture
