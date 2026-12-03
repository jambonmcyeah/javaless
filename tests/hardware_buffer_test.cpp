#include <javaless/backend/ndk/hardware_buffer.hpp>
#include <javaless/graphics/hardware_buffer.hpp>

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <optional>
#include <exception>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace hardware_test {

// An explicit hardware-capable composition leaves the selected ordinary test
// provider honest about the capabilities it implements itself.
struct Provider : jl::DefaultBackend {
    using HardwareBuffer = jl::backend::ndk::HardwareBuffer;
};
struct OtherProvider : Provider {};
struct HardwareOnlyProvider {
    using State = void;
    using HardwareBuffer = jl::backend::ndk::HardwareBuffer;
    using Parcel = void;
};

using Buffer = jl::graphics::HardwareBuffer<Provider>;
using Mapping = jl::graphics::RgbaMapping<Provider>;
using Fence = jl::graphics::SyncFence<Provider>;
using Description = jl::graphics::HardwareBufferDescription<Provider>;
using Format = jl::graphics::HardwareBufferFormat<Provider>;
using Usage = jl::graphics::HardwareBufferUsage<Provider>;
using Flag = jl::graphics::HardwareBufferUsageFlag<Provider>;

struct MissingUnlock : jl::backend::ndk::RgbaMapping {
    MissingUnlock(MissingUnlock&&) noexcept = default;
    MissingUnlock& operator=(MissingUnlock&&) noexcept = default;
    jl::backend::ndk::Result<jl::backend::ndk::SyncFence> unlock() noexcept = delete;
};
struct WrongErrorDomain : jl::backend::ndk::RgbaMapping {
    WrongErrorDomain(WrongErrorDomain&&) noexcept = default;
    WrongErrorDomain& operator=(WrongErrorDomain&&) noexcept = default;
    jl::Result<jl::backend::ndk::SyncFence, jl::Error<Provider>> unlock() noexcept;
};
struct ThrowingOperation : jl::backend::ndk::RgbaMapping {
    ThrowingOperation(ThrowingOperation&&) noexcept = default;
    ThrowingOperation& operator=(ThrowingOperation&&) noexcept = default;
    // Type-only rejection fixture; no throwing operation is implemented.
    using Signature = jl::backend::ndk::Result<jl::backend::ndk::SyncFence>();
    inline static Signature* unlock = nullptr;
};

class [[clang::trivial_abi]] WrongFenceDomain {
public:
    using Domain = jl::semantic::FrontendDomain<Provider>;
    using is_resource_type = std::true_type;
    WrongFenceDomain() noexcept = default;
    WrongFenceDomain(const WrongFenceDomain&) = delete;
    WrongFenceDomain& operator=(const WrongFenceDomain&) = delete;
    WrongFenceDomain(WrongFenceDomain&&) noexcept = default;
    WrongFenceDomain& operator=(WrongFenceDomain&&) noexcept = default;
    ~WrongFenceDomain() noexcept = default;
    [[nodiscard]] bool has_fence() const noexcept { return descriptor_ >= 0; }
private:
    int descriptor_ = -1;
};

template<class T>
concept ExposesNativeOwner = requires(const T& value) { value.native_handle(); };
template<class T>
concept ExposesBackend = requires(const T& value) { value.backend(); };

} // namespace hardware_test

// This host-only backend owns ordinary C++ metadata and storage. It exercises
// generic frontend/reference semantics; it does not claim Android functionality.
namespace metadata_backend {
struct Domain {};
using Code = jl::semantic::ErrorCode<Domain>;
using Error = jl::semantic::Error<Domain>;
template<class T> using Result = jl::semantic::Result<Domain, T>;
using Description = jl::semantic::HardwareBufferDescription<Domain>;
using Usage = jl::semantic::HardwareBufferUsage<Domain>;
using Flag = jl::semantic::HardwareBufferUsageFlag<Domain>;

struct Counts {
    int live_storage = 0;
    int buffer_moves = 0;
    int buffer_destructions = 0;
    int mapping_moves = 0;
    int mapping_destructions = 0;
    int fence_moves = 0;
    int fence_destructions = 0;
    bool observed_acquire_fence = false;
} counts;

struct Storage {
    explicit Storage(Description value) noexcept : description(value),
        bytes(static_cast<std::size_t>(value.width) * value.height * 4) {
        description.stride_pixels = description.width;
        ++counts.live_storage;
    }
    ~Storage() noexcept { --counts.live_storage; }
    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;
    Description description;
    std::vector<std::byte> bytes;
    bool mapped = false;
};

class Fence {
public:
    using Domain = metadata_backend::Domain;
    Fence() noexcept = default;
    explicit Fence(bool present) noexcept : metadata_(present ? 96 : 0, 'f'), present_(present) {}
    ~Fence() noexcept { ++counts.fence_destructions; }
    Fence(const Fence&) = delete;
    Fence& operator=(const Fence&) = delete;
    Fence(Fence&& other) noexcept : metadata_(std::move(other.metadata_)),
        present_(std::exchange(other.present_, false)) { ++counts.fence_moves; }
    Fence& operator=(Fence&& other) noexcept {
        if (this != &other) {
            metadata_ = std::move(other.metadata_);
            present_ = std::exchange(other.present_, false);
            ++counts.fence_moves;
        }
        return *this;
    }
    [[nodiscard]] bool has_fence() const noexcept { return present_; }
private:
    std::string metadata_;
    bool present_ = false;
};

class Mapping {
public:
    using Domain = metadata_backend::Domain;
    using Fence = metadata_backend::Fence;
    explicit Mapping(std::shared_ptr<Storage> storage) noexcept : storage_(std::move(storage)) {}
    ~Mapping() noexcept { reset(); ++counts.mapping_destructions; }
    Mapping(const Mapping&) = delete;
    Mapping& operator=(const Mapping&) = delete;
    Mapping(Mapping&& other) noexcept : storage_(std::move(other.storage_)) { ++counts.mapping_moves; }
    Mapping& operator=(Mapping&& other) noexcept {
        if (this != &other) {
            reset();
            storage_ = std::move(other.storage_);
            ++counts.mapping_moves;
        }
        return *this;
    }
    [[nodiscard]] std::span<std::byte> bytes() const noexcept {
        return storage_ ? std::span<std::byte>(storage_->bytes) : std::span<std::byte>{};
    }
    [[nodiscard]] std::size_t stride_bytes() const noexcept {
        return storage_ ? static_cast<std::size_t>(storage_->description.width) * 4 : 0;
    }
    [[nodiscard]] Result<Fence> unlock() noexcept {
        if (!storage_) return std::unexpected(Error{Code::invalid_state(), "Mapping is closed"});
        reset();
        return Fence{true};
    }
private:
    void reset() noexcept {
        if (storage_) {
            storage_->mapped = false;
            storage_.reset();
        }
    }
    std::shared_ptr<Storage> storage_;
};

template<bool Marked>
struct ResourceMarker {};
template<>
struct ResourceMarker<true> { using is_resource_type = std::true_type; };

template<bool InvalidOptIn = false>
class Buffer : public ResourceMarker<InvalidOptIn> {
public:
    using Domain = metadata_backend::Domain;
    using Mapping = metadata_backend::Mapping;
    using Fence = metadata_backend::Fence;
    Buffer() noexcept = default;
    ~Buffer() noexcept { ++counts.buffer_destructions; }
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;
    Buffer(Buffer&& other) noexcept : storage_(std::move(other.storage_)),
        metadata_(std::move(other.metadata_)) { ++counts.buffer_moves; }
    Buffer& operator=(Buffer&& other) noexcept {
        if (this != &other) {
            storage_ = std::move(other.storage_);
            metadata_ = std::move(other.metadata_);
            ++counts.buffer_moves;
        }
        return *this;
    }
    [[nodiscard]] static Result<Buffer> allocate(jl::ref<const Description> description) noexcept {
        if (description->width == 0 || description->width > 8 || description->height == 0 ||
            description->height > 8 || description->layers != 1) {
            return std::unexpected(Error{Code::invalid_argument(), "Unsupported fixture dimensions"});
        }
        return Buffer{std::make_shared<Storage>(*description)};
    }
    [[nodiscard]] Result<Description> describe() const noexcept {
        if (!storage_) return std::unexpected(Error{Code::invalid_state(), "Buffer is empty"});
        return storage_->description;
    }
    [[nodiscard]] Result<Mapping> lock_rgba8888(Usage usage,
        std::optional<jl::ref<const Fence>> acquire_fence) const noexcept {
        if (!storage_) return std::unexpected(Error{Code::invalid_state(), "Buffer is empty"});
        if (!usage.supports(Flag::cpu_write()) || usage.supports(Flag::gpu_sampled())) {
            return std::unexpected(Error{Code::invalid_argument(), "A CPU write mapping is required"});
        }
        if (storage_->mapped) return std::unexpected(Error{Code::invalid_state(), "Already mapped"});
        counts.observed_acquire_fence = acquire_fence && acquire_fence->get().has_fence();
        storage_->mapped = true;
        return Mapping{storage_};
    }
private:
    explicit Buffer(std::shared_ptr<Storage> storage) noexcept
        : storage_(std::move(storage)), metadata_(96, 'b') {}
    std::shared_ptr<Storage> storage_;
    std::string metadata_;
};

struct Provider {
    using State = void;
    using HardwareBuffer = Buffer<>;
    using Parcel = void;
};
struct InvalidProvider {
    using State = void;
    using HardwareBuffer = Buffer<true>;
    using Parcel = void;
};
using FrontBuffer = jl::graphics::HardwareBuffer<Provider>;
using FrontFence = jl::graphics::SyncFence<Provider>;
using FrontMapping = jl::graphics::RgbaMapping<Provider>;

template<class T>
concept HasHardwareFrontend = requires { typename jl::graphics::HardwareBuffer<T>; };

static_assert(jl::backend::SyncFence<Fence>);
static_assert(jl::backend::RgbaMapping<Mapping>);
static_assert(jl::backend::HardwareBuffer<Buffer<>>);
static_assert(jl::backend::Backend<Provider>);
static_assert(!jl::ResourceType<Buffer<>> && !jl::ResourceType<Fence>);
static_assert(!jl::ResourceReferenceOwner<Buffer<>> && !jl::ResourceReferenceOwner<Fence>);
static_assert(!jl::ResourceReferenceOwner<FrontBuffer> && !jl::ResourceReferenceOwner<FrontFence>);
static_assert(!__is_trivially_relocatable(FrontBuffer) && !__is_trivially_relocatable(FrontFence));
static_assert(sizeof(FrontBuffer) == sizeof(Buffer<>) && sizeof(FrontBuffer) > sizeof(void*));
static_assert(sizeof(jl::ref<FrontBuffer>) == sizeof(void*));
static_assert(sizeof(jl::ref<FrontFence>) == sizeof(void*));
static_assert(std::same_as<decltype(std::declval<jl::ref<FrontBuffer>>().get()), FrontBuffer&>);
static_assert(std::same_as<decltype(std::declval<jl::ref<const FrontBuffer>>().get()), const FrontBuffer&>);
static_assert(!std::is_constructible_v<jl::ref<FrontBuffer>, FrontBuffer&&>);
static_assert(jl::ResourceType<Buffer<true>>);
static_assert(!jl::ResourceReferenceOwner<Buffer<true>>);
static_assert(!jl::backend::HardwareBuffer<Buffer<true>>);
static_assert(!jl::backend::Backend<InvalidProvider>);
static_assert(!HasHardwareFrontend<InvalidProvider>);
static_assert(!HasHardwareFrontend<jl::DefaultBackend>);
} // namespace metadata_backend

static_assert(jl::backend::HardwareBufferProvider<hardware_test::Provider>);
static_assert(jl::backend::Backend<hardware_test::Provider>);
static_assert(jl::backend::Backend<hardware_test::HardwareOnlyProvider>);
static_assert(std::is_nothrow_default_constructible_v<
    jl::graphics::HardwareBuffer<hardware_test::HardwareOnlyProvider>>);
static_assert(!jl::backend::RgbaMapping<hardware_test::MissingUnlock>);
static_assert(!jl::backend::RgbaMapping<hardware_test::WrongErrorDomain>);
static_assert(!jl::backend::RgbaMapping<hardware_test::ThrowingOperation>);
static_assert(jl::ResourceReferenceOwner<hardware_test::WrongFenceDomain>);
static_assert(!jl::backend::SyncFence<hardware_test::WrongFenceDomain>);
static_assert(sizeof(hardware_test::Buffer) == sizeof(jl::backend::ndk::HardwareBuffer));
static_assert(sizeof(jl::ref<hardware_test::Buffer>) == sizeof(AHardwareBuffer*));
static_assert(sizeof(jl::ref<hardware_test::Fence>) == sizeof(int));
static_assert(sizeof(jl::ref<hardware_test::Mapping>) == sizeof(void*));
static_assert(jl::ResourceReferenceOwner<hardware_test::Buffer>);
static_assert(jl::ResourceReferenceOwner<hardware_test::Fence>);
static_assert(!jl::ResourceReferenceOwner<hardware_test::Mapping>);
static_assert(!hardware_test::ExposesBackend<hardware_test::Buffer>);
static_assert(!hardware_test::ExposesNativeOwner<hardware_test::Buffer>);
static_assert(!std::is_default_constructible_v<hardware_test::Format>);
static_assert(!std::is_constructible_v<hardware_test::Format, int>);
static_assert(!std::is_convertible_v<hardware_test::Format, int>);
static_assert(!std::is_default_constructible_v<hardware_test::Flag>);
static_assert(!std::is_constructible_v<hardware_test::Flag, int>);
static_assert(!std::is_convertible_v<hardware_test::Flag, int>);
static_assert(!std::is_constructible_v<hardware_test::Usage, std::uint32_t>);
static_assert(!std::is_same_v<hardware_test::Description, jl::backend::ndk::HardwareBufferDescription>);
static_assert(!std::is_same_v<hardware_test::Format, jl::backend::ndk::HardwareBufferFormat>);
static_assert(!std::is_same_v<hardware_test::Flag, jl::backend::ndk::HardwareBufferUsageFlag>);
static_assert(!std::is_same_v<hardware_test::Usage, jl::backend::ndk::HardwareBufferUsage>);
static_assert(!std::is_same_v<jl::Error<hardware_test::Provider>, jl::backend::ndk::Error>);
static_assert(!std::is_same_v<jl::Error<hardware_test::Provider>, jl::Error<>>);
static_assert(!std::is_same_v<jl::Error<hardware_test::Provider>, jl::Error<hardware_test::OtherProvider>>);
static_assert(std::is_same_v<typename decltype(std::declval<const hardware_test::Buffer&>().description())::error_type,
                             jl::Error<hardware_test::Provider>>);
static_assert(std::is_same_v<typename decltype(std::declval<hardware_test::Mapping&>().unlock())::value_type,
                             hardware_test::Fence>);
static_assert(jl::semantic::hardware_buffer_codes_correspond<
    jl::semantic::FrontendDomain<hardware_test::Provider>, jl::backend::ndk::NdkDomain>());
static_assert(jl::semantic::map_hardware_buffer_format<jl::backend::ndk::NdkDomain>(
    hardware_test::Format::rgba8_unorm()) == jl::backend::ndk::HardwareBufferFormat::rgba8_unorm());
static_assert(jl::semantic::map_hardware_buffer_usage_flag<jl::backend::ndk::NdkDomain>(
    hardware_test::Flag::gpu_sampled()) == jl::backend::ndk::HardwareBufferUsageFlag::gpu_sampled());

struct AHardwareBuffer {
    AHardwareBuffer_Desc description{};
    std::vector<std::byte> storage;
    int references = 1;
    bool mapped = false;
};

namespace {

struct FakeNdk {
    int live_buffers = 0;
    int allocate_calls = 0;
    int release_calls = 0;
    std::uint64_t last_lock_usage = 0;
    int last_acquire_fence = -1;
    int acquire_calls = 0;
    int lock_calls = 0;
    int unlock_calls = 0;
    int blocking_unlocks = 0;
    int allocate_error = 0;
    int lock_error = 0;
    int unlock_error = 0;
    int release_fence = -1;
    bool null_mapping = false;
    std::optional<std::uint32_t> forced_stride;
} fake;

int checks = 0;

void check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "Hardware buffer test failed: %s\n", message);
        std::terminate();
    }
}

void reset() noexcept {
    check(fake.live_buffers == 0, "previous test leaked a buffer reference");
    fake = {};
}

AHardwareBuffer_Desc rgba_description() noexcept {
    return {.width = 3, .height = 2, .layers = 1,
            .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
            .usage = AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, .stride = 0, .rfu0 = 0, .rfu1 = 0};
}

int descriptor() noexcept {
    const int result = open("/dev/null", O_RDONLY | O_CLOEXEC);
    check(result >= 0, "could not open a test fence descriptor");
    return result;
}

bool is_closed(int descriptor) noexcept {
    errno = 0;
    return fcntl(descriptor, F_GETFD) == -1 && errno == EBADF;
}

void owner_and_mapping_lifetimes() noexcept {
    reset();
    auto allocated = jl::backend::ndk::HardwareBuffer::allocate(rgba_description());
    check(allocated.has_value(), "allocation failed");
    auto buffer = std::move(*allocated);
    check(allocated->native_handle() == nullptr, "moved-from buffer retained ownership");
    check(fake.live_buffers == 1, "allocation did not retain one buffer");
    {
        auto mapping = buffer.lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
        check(mapping.has_value(), "mapping failed");
        check(mapping->stride_bytes() == 20 && mapping->bytes().size() == 40,
              "mapping did not retain row padding in its bounded span");
        check(fake.acquire_calls == 1, "mapping did not retain its own buffer reference");
        buffer = {};
        check(fake.live_buffers == 1, "mapping lost storage when original owner was destroyed");
        mapping->bytes().back() = std::byte{0x5a};
        auto moved = std::move(*mapping);
        check(mapping->bytes().empty(), "moved-from mapping retained a live-looking view");
        check(moved.bytes().back() == std::byte{0x5a}, "mapping move lost storage");
    }
    check(fake.live_buffers == 0, "mapping leaked its retained reference");
    check(fake.unlock_calls == 1 && fake.blocking_unlocks == 1,
          "early return did not unlock exactly once synchronously");
}

void explicit_unlock_transfers_fence() noexcept {
    reset();
    {
        auto buffer = jl::backend::ndk::HardwareBuffer::allocate(rgba_description());
        auto mapping = buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
        const int output = descriptor();
        fake.release_fence = output;
        auto fence = mapping->unlock();
        check(fence && fence->native_handle() == output, "unlock lost the release fence");
        check(mapping->bytes().empty(), "unlock retained access to unmapped storage");
        check(!mapping->unlock(), "double unlock was allowed");
        const int transferred = fence->release();
        check(transferred == output && fence->native_handle() == -1,
              "fence release did not transfer ownership");
        check(!is_closed(transferred), "release closed the transferred descriptor");
        close(transferred);
    }
    check(fake.unlock_calls == 1 && fake.blocking_unlocks == 0,
          "explicit unlock was repeated by the mapping destructor");
    check(fake.live_buffers == 0, "explicit unlock leaked a buffer reference");
}

void errors_release_resources() noexcept {
    reset();
    fake.allocate_error = -ENOMEM;
    auto allocation = jl::backend::ndk::HardwareBuffer::allocate(rgba_description());
    check(!allocation && allocation.error().native_code == -ENOMEM,
          "allocation error did not preserve the native status");
    fake.allocate_error = 0;
    {
        auto buffer = jl::backend::ndk::HardwareBuffer::allocate(rgba_description());
        fake.lock_error = -EACCES;
        auto denied = buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
        check(!denied && denied.error().native_code == -EACCES,
              "lock failure lost the native status");
        check(buffer->native_handle()->references == 1 && fake.unlock_calls == 0,
              "failed lock leaked a reference or unlocked an unacquired mapping");
        fake.lock_error = 0;
        fake.null_mapping = true;
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN),
              "successful lock with a null address was accepted");
        check(fake.unlock_calls == 1, "null mapping was not unlocked");
        fake.null_mapping = false;
        auto mapped = buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
        const int output = descriptor();
        fake.release_fence = output;
        fake.unlock_error = -EIO;
        auto failed = mapped->unlock();
        check(!failed && failed.error().native_code == -EIO, "unlock error was lost");
        check(is_closed(output), "failed unlock leaked a returned fence");
        check(mapped->bytes().empty(), "failed unlock retained a usable-looking mapping");
    }
    check(fake.live_buffers == 0 && fake.unlock_calls == 2,
          "error cleanup leaked or performed a second unlock");
}

void format_and_usage_validation() noexcept {
    reset();
    {
        auto buffer = jl::backend::ndk::HardwareBuffer::allocate(rgba_description());
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE),
              "non-CPU mapping usage was accepted");
        check(!buffer->lock_rgba8888(0), "empty mapping usage was accepted");
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN),
              "read-only lock exposed a writable mapping");
        buffer->native_handle()->description.layers = 2;
        auto layered = buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
        check(!layered && layered.error().code == jl::backend::ndk::ErrorCode::not_supported(),
              "multiple layers were treated as a flat image");
        buffer->native_handle()->description.layers = 1;
        buffer->native_handle()->description.format = 0x21;
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN),
              "non-RGBA buffer was treated as RGBA8888");
    }
    fake.forced_stride = 2;
    {
        auto buffer = jl::backend::ndk::HardwareBuffer::allocate(rgba_description());
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN),
              "stride narrower than visible pixels was accepted");
    }
    check(fake.lock_calls == 0, "invalid descriptions reached the NDK lock call");
    jl::backend::ndk::HardwareBuffer empty;
    check(!empty.description() && !empty.lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN),
          "empty owner allowed buffer access");
}

void move_assignment_releases_previous_resources() noexcept {
    reset();
    {
        auto first = jl::backend::ndk::HardwareBuffer::allocate(rgba_description());
        auto second = jl::backend::ndk::HardwareBuffer::allocate(rgba_description());
        auto left = first->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
        auto right = second->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
        *left = std::move(*right);
        check(fake.unlock_calls == 1 && right->bytes().empty(),
              "mapping assignment did not release its previous mapping");
    }
    check(fake.unlock_calls == 2 && fake.live_buffers == 0,
          "moved mappings were not each released exactly once");
    const int old_descriptor = descriptor();
    const int new_descriptor = descriptor();
    {
        auto first = jl::backend::ndk::SyncFence::adopt(old_descriptor);
        auto second = jl::backend::ndk::SyncFence::adopt(new_descriptor);
        first = std::move(second);
        check(is_closed(old_descriptor) && !is_closed(new_descriptor),
              "fence assignment did not replace ownership correctly");
        check(second.native_handle() == -1, "moved-from fence retained ownership");
    }
    check(is_closed(new_descriptor), "fence destructor leaked its descriptor");
}

hardware_test::Description frontend_description() noexcept {
    return {.width = 3, .height = 2, .layers = 1,
            .format = hardware_test::Format::rgba8_unorm(),
            .usage = {hardware_test::Flag::cpu_write()}, .stride_pixels = 0};
}

void frontend_resource_borrowing_and_mapping() noexcept {
    reset();
    {
        const auto description = frontend_description();
        auto allocation = hardware_test::Buffer::allocate(description);
        check(allocation.has_value(), "frontend allocation failed");
        auto owner = std::move(*allocation);
        check(!allocation->description(), "moved-from frontend retained a usable backend owner");
        const auto initial_allocations = fake.allocate_calls;
        const auto initial_acquires = fake.acquire_calls;
        const auto initial_releases = fake.release_calls;
        {
            jl::ref borrowed = owner;
            jl::ref copied = borrowed;
            jl::ref moved = std::move(copied);
            jl::ref<const hardware_test::Buffer> immutable = moved;
            auto actual = immutable->description();
            check(actual && actual->width == 3 && actual->height == 2 && actual->stride_pixels == 5,
                  "frontend description lost native dimensions or row padding");
            check(actual->usage.supports(hardware_test::Flag::cpu_write()) &&
                      actual->format == hardware_test::Format::rgba8_unorm(),
                  "frontend domain values did not roundtrip through explicit NDK encoding");
            check(fake.allocate_calls == initial_allocations && fake.acquire_calls == initial_acquires &&
                      fake.release_calls == initial_releases,
                  "nested frontend borrow allocated, retained, or released a native resource");
        }
        check(fake.release_calls == initial_releases && fake.live_buffers == 1,
              "borrowed facade destruction released frontend/backend ownership");
        jl::ref snapshot = owner;
        {
            auto mapping = snapshot->lock_rgba8888({hardware_test::Flag::cpu_write()});
            check(mapping.has_value(), "frontend mapping failed");
            check(fake.acquire_calls == initial_acquires + 1 && mapping->stride_bytes() == 20 &&
                      mapping->bytes().size() == 40,
                  "frontend mapping failed to retain the bounded backend storage");
            jl::ref mapping_ref = *mapping;
            check(std::addressof(mapping_ref.get()) == std::addressof(*mapping),
                  "composite mapping ref did not use an ordinary object reference");
            owner = {};
            check(fake.live_buffers == 1 && snapshot->description().has_value(),
                  "snapshot followed the emptied owner address instead of its live native identity");
            mapping_ref->bytes().back() = std::byte{0x29};
            auto moved_mapping = std::move(*mapping);
            check(mapping->bytes().empty() && moved_mapping.bytes().back() == std::byte{0x29},
                  "frontend mapping move lost storage or left a live-looking source view");
        }
        check(fake.live_buffers == 0 && fake.unlock_calls == 1 && fake.blocking_unlocks == 1,
              "frontend mapping destruction did not synchronously unlock and release once");
    }
    check(fake.allocate_calls == 1 && fake.acquire_calls == 1 && fake.release_calls == 2,
          "frontend ownership added native operations beyond allocation and the real mapping retain");
}

void frontend_fence_and_error_domains() noexcept {
    reset();
    const auto description = frontend_description();
    {
        auto buffer = hardware_test::Buffer::allocate(description);
        check(buffer.has_value(), "frontend fence fixture allocation failed");
        auto mapping = buffer->lock_rgba8888({hardware_test::Flag::cpu_write()});
        check(mapping.has_value(), "frontend fence fixture mapping failed");
        const int output = descriptor();
        fake.release_fence = output;
        auto fence = mapping->unlock();
        check(fence && fence->has_fence() && mapping->bytes().empty(),
              "frontend unlock lost its fence or retained mapped storage");
        {
            jl::ref borrowed_fence = *fence;
            jl::ref<const hardware_test::Fence> copied = borrowed_fence;
            check(copied->has_fence() && !is_closed(output), "frontend fence borrow changed ownership");
        }
        check(!is_closed(output), "borrowed frontend fence destructor closed the native descriptor");
        {
            auto next_mapping = buffer->lock_rgba8888({hardware_test::Flag::cpu_write()}, *fence);
            check(next_mapping && fake.last_acquire_fence == output && !is_closed(output),
                  "frontend acquire fence was not passed through as a borrowed backend fence");
        }
        std::optional<hardware_test::Fence> retained;
        retained.emplace(std::move(*fence));
        check(!fence->has_fence() && retained->has_fence(), "frontend fence move did not transfer ownership");
        retained.reset();
        check(is_closed(output), "frontend fence destruction did not release the backend descriptor");

        auto denied = buffer->lock_rgba8888({hardware_test::Flag::gpu_sampled()});
        check(!denied && denied.error().code == jl::ErrorCode<hardware_test::Provider>::invalid_argument(),
              "invalid frontend mapping usage did not return its own error domain");
        auto failed_mapping = buffer->lock_rgba8888({hardware_test::Flag::cpu_write()});
        check(failed_mapping.has_value(), "frontend failure fixture mapping failed");
        const int failed_output = descriptor();
        fake.release_fence = failed_output;
        fake.unlock_error = -EIO;
        auto failed_fence = failed_mapping->unlock();
        check(!failed_fence && failed_fence.error().native_code == -EIO &&
                  failed_fence.error().code == jl::ErrorCode<hardware_test::Provider>::platform_error(),
              "frontend error conversion lost semantic code or native status");
        check(is_closed(failed_output) && failed_mapping->bytes().empty(),
              "frontend error path leaked an output fence or left mapped storage usable");
    }
    check(fake.live_buffers == 0 && fake.unlock_calls == 3,
          "frontend fence/error cleanup leaked or unlocked twice");
    fake.unlock_error = 0;
    const auto before = fake.allocate_calls;
    auto invalid = description;
    invalid.width = 0;
    const auto rejected = hardware_test::Buffer::allocate(invalid);
    check(!rejected && rejected.error().code == jl::ErrorCode<hardware_test::Provider>::invalid_argument() &&
              fake.allocate_calls == before,
          "invalid frontend dimensions reached the native allocator");
    fake.allocate_error = -ENOMEM;
    auto failed = hardware_test::Buffer::allocate(description);
    check(!failed && failed.error().native_code == -ENOMEM &&
              failed.error().code == jl::ErrorCode<hardware_test::Provider>::platform_error(),
          "frontend allocation lost the backend error code or native allocation status");
}

void ordinary_backend_reference_fallback() noexcept {
    using Provider = metadata_backend::Provider;
    using Buffer = metadata_backend::FrontBuffer;
    using Fence = metadata_backend::FrontFence;
    using Flag = jl::graphics::HardwareBufferUsageFlag<Provider>;
    auto& counts = metadata_backend::counts;
    check(counts.live_storage == 0, "ordinary backend fixture retained old storage");
    counts = {};
    {
        jl::graphics::HardwareBufferDescription<Provider> description{
            .width = 3, .height = 2, .layers = 1,
            .format = jl::graphics::HardwareBufferFormat<Provider>::rgba8_unorm(),
            .usage = {Flag::cpu_write()}, .stride_pixels = 0,
        };
        auto allocated = Buffer::allocate(description);
        check(allocated.has_value(), "ordinary metadata backend allocation failed");
        auto owner = std::move(*allocated);
        const auto initial_moves = counts.buffer_moves;
        const auto initial_destructions = counts.buffer_destructions;
        {
            jl::ref borrowed = owner;
            jl::ref copied = borrowed;
            jl::ref moved = std::move(copied);
            jl::ref<const Buffer> constant = moved;
            check(std::addressof(borrowed.get()) == std::addressof(owner) &&
                      std::addressof(moved.get()) == std::addressof(owner) &&
                      std::addressof(constant.get()) == std::addressof(owner),
                  "ordinary frontend references did not retain the original object address");
            const auto actual = constant->description();
            check(actual && actual->width == 3 && actual->height == 2 && actual->stride_pixels == 3,
                  "ordinary metadata backend lost its typed description");
            check(counts.buffer_moves == initial_moves && counts.buffer_destructions == initial_destructions,
                  "ordinary reference construction or copying touched the backend owner");
        }
        check(counts.buffer_moves == initial_moves && counts.buffer_destructions == initial_destructions,
              "ordinary reference destruction touched the backend owner");

        description.width = 4;
        auto replacement = Buffer::allocate(description);
        check(replacement.has_value(), "ordinary replacement buffer allocation failed");
        jl::ref binding = owner;
        binding = std::move(*replacement);
        const auto rebound_description = owner.description();
        check(std::addressof(binding.get()) == std::addressof(owner) &&
                  rebound_description && rebound_description->width == 4 && counts.live_storage == 1,
              "ordinary reference assignment rebound instead of writing through to its owner");

        auto mapping = owner.lock_rgba8888({Flag::cpu_write()});
        check(mapping && mapping->bytes().size() == 32 && mapping->stride_bytes() == 16,
              "ordinary backend mapping did not expose its retained storage");
        const auto mapping_moves = counts.mapping_moves;
        const auto mapping_destructions = counts.mapping_destructions;
        {
            jl::ref borrowed = *mapping;
            jl::ref copied = borrowed;
            check(std::addressof(copied.get()) == std::addressof(*mapping),
                  "ordinary mapping borrow copied its owning object");
            copied->bytes().front() = std::byte{0x71};
            check(mapping->bytes().front() == std::byte{0x71},
                  "ordinary mapping borrow did not alias the mapped bytes");
        }
        check(counts.mapping_moves == mapping_moves && counts.mapping_destructions == mapping_destructions,
              "ordinary mapping reference lifetime touched backend ownership");

        auto fence = mapping->unlock();
        check(fence && fence->has_fence() && mapping->bytes().empty(),
              "ordinary backend unlock did not end the mapping and return its fence");
        const auto fence_moves = counts.fence_moves;
        const auto fence_destructions = counts.fence_destructions;
        {
            jl::ref borrowed = *fence;
            jl::ref copied = borrowed;
            jl::ref<const Fence> constant = copied;
            check(std::addressof(constant.get()) == std::addressof(*fence) && constant->has_fence(),
                  "ordinary frontend fence borrow did not retain its original object address");
        }
        check(counts.fence_moves == fence_moves && counts.fence_destructions == fence_destructions,
              "ordinary fence references moved or destroyed metadata ownership");

        auto retained_mapping = owner.lock_rgba8888({Flag::cpu_write()}, *fence);
        check(retained_mapping && counts.observed_acquire_fence && fence->has_fence(),
              "ordinary acquire fence did not cross the frontend as a borrowed backend object");
        owner = {};
        check(counts.live_storage == 1 && retained_mapping->bytes().size() == 32,
              "ordinary mapping lost storage when its original owner was cleared");
        auto moved_mapping = std::move(*retained_mapping);
        check(retained_mapping->bytes().empty() && moved_mapping.bytes().size() == 32,
              "ordinary mapping move did not transfer retained storage");
    }
    check(counts.live_storage == 0, "ordinary backend mapping leaked retained storage");
}

} // namespace

extern "C" {

int AHardwareBuffer_allocate(const AHardwareBuffer_Desc* description, AHardwareBuffer** output) noexcept {
    ++fake.allocate_calls;
    if (fake.allocate_error != 0) return fake.allocate_error;
    auto* buffer = new AHardwareBuffer;
    buffer->description = *description;
    buffer->description.stride = fake.forced_stride.value_or(description->width + 2);
    buffer->storage.resize(static_cast<std::size_t>(buffer->description.stride) *
                           buffer->description.height * 4);
    ++fake.live_buffers;
    *output = buffer;
    return 0;
}

void AHardwareBuffer_acquire(AHardwareBuffer* buffer) noexcept {
    ++buffer->references;
    ++fake.acquire_calls;
}

void AHardwareBuffer_release(AHardwareBuffer* buffer) noexcept {
    ++fake.release_calls;
    if (--buffer->references == 0) {
        --fake.live_buffers;
        delete buffer;
    }
}

void AHardwareBuffer_describe(const AHardwareBuffer* buffer, AHardwareBuffer_Desc* description) noexcept {
    *description = buffer->description;
}

int AHardwareBuffer_lock(AHardwareBuffer* buffer, std::uint64_t usage, std::int32_t fence,
                         const ARect*, void** address) noexcept {
    ++fake.lock_calls;
    fake.last_lock_usage = usage;
    fake.last_acquire_fence = fence;
    if (fake.lock_error != 0) return fake.lock_error;
    check(!buffer->mapped, "double lock reached fake NDK");
    buffer->mapped = true;
    *address = fake.null_mapping ? nullptr : buffer->storage.data();
    return 0;
}

int AHardwareBuffer_unlock(AHardwareBuffer* buffer, std::int32_t* fence) noexcept {
    check(buffer->mapped, "double unlock reached fake NDK");
    buffer->mapped = false;
    ++fake.unlock_calls;
    if (fence) {
        *fence = std::exchange(fake.release_fence, -1);
    } else {
        ++fake.blocking_unlocks;
    }
    return fake.unlock_error;
}

} // extern "C"

int main() noexcept {
    owner_and_mapping_lifetimes();
    explicit_unlock_transfers_fence();
    errors_release_resources();
    format_and_usage_validation();
    move_assignment_releases_previous_resources();
    frontend_resource_borrowing_and_mapping();
    frontend_fence_and_error_domains();
    ordinary_backend_reference_fallback();
    std::printf("Hardware buffer ownership and mapping: %d checks passed\n", checks);
    return 0;
}
