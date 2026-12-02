#include <javaless/backend/ndk/hardware_buffer.hpp>

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <optional>
#include <exception>
#include <type_traits>
#include <utility>
#include <vector>

namespace hardware_test {
struct Provider {
    using HardwareBuffer = jl::backend::ndk::HardwareBuffer;
    using RgbaMapping = jl::backend::ndk::RgbaMapping;
    using SyncFence = jl::backend::ndk::SyncFence;
};
using Buffer = Provider::HardwareBuffer;
using Mapping = Provider::RgbaMapping;
using Fence = Provider::SyncFence;
using Description = jl::backend::ndk::HardwareBufferDescription;
using Format = jl::backend::ndk::HardwareBufferFormat;
using Usage = jl::backend::ndk::HardwareBufferUsage;
using Flag = jl::backend::ndk::HardwareBufferUsageFlag;
using FrontDomain = jl::semantic::FrontendDomain<Provider>;

struct MissingUnlock : Mapping {
    MissingUnlock(MissingUnlock&&) noexcept = default;
    MissingUnlock& operator=(MissingUnlock&&) noexcept = default;
    jl::backend::ndk::Result<Fence> unlock() noexcept = delete;
};
struct WrongErrorDomain : Mapping {
    WrongErrorDomain(WrongErrorDomain&&) noexcept = default;
    WrongErrorDomain& operator=(WrongErrorDomain&&) noexcept = default;
    jl::semantic::Result<FrontDomain, Fence> unlock() noexcept;
};
struct ThrowingOperation : Mapping {
    ThrowingOperation(ThrowingOperation&&) noexcept = default;
    ThrowingOperation& operator=(ThrowingOperation&&) noexcept = default;
    // Invalid signature fixture only; no throwing operation is implemented.
    using Signature = jl::backend::ndk::Result<Fence>();
    inline static Signature* unlock = nullptr;
};
} // namespace hardware_test

static_assert(jl::backend::HardwareBufferProvider<hardware_test::Provider>);
static_assert(!jl::backend::RgbaMappingBackend<hardware_test::MissingUnlock>);
static_assert(!jl::backend::RgbaMappingBackend<hardware_test::WrongErrorDomain>);
static_assert(!jl::backend::RgbaMappingBackend<hardware_test::ThrowingOperation>);
static_assert(sizeof(hardware_test::Buffer) == sizeof(AHardwareBuffer*));
static_assert(sizeof(jl::ref<hardware_test::Buffer>) == sizeof(AHardwareBuffer*));
static_assert(sizeof(jl::ref<hardware_test::Fence>) == sizeof(int));
static_assert(sizeof(jl::ref<hardware_test::Mapping>) == sizeof(void*));
static_assert(!jl::enable_resource_ref<hardware_test::Mapping>);
static_assert(!std::is_assignable_v<jl::ref<hardware_test::Buffer>&, jl::ref<hardware_test::Buffer>>);
static_assert(!std::is_convertible_v<jl::ref<hardware_test::Buffer>, hardware_test::Buffer&>);
static_assert(!std::is_constructible_v<jl::ref<hardware_test::Buffer>, hardware_test::Buffer&&>);
static_assert(!std::is_same_v<jl::semantic::Error<hardware_test::FrontDomain>, jl::backend::ndk::Error>);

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

hardware_test::Description native_typed_description() noexcept {
    return {.width = 3, .height = 2, .layers = 1,
            .format = hardware_test::Format::rgba8_unorm(),
            .usage = {hardware_test::Flag::cpu_write()}, .stride_pixels = 0};
}

void native_typed_resource_borrowing_and_mapping() noexcept {
    reset();
    {
        const auto description = native_typed_description();
        auto allocation = hardware_test::Buffer::allocate(description);
        check(allocation.has_value(), "typed NDK allocation failed");
        auto owner = std::move(*allocation);
        check(!allocation->describe(), "moved-from typed NDK retained a usable backend owner");
        const auto initial_allocations = fake.allocate_calls;
        const auto initial_acquires = fake.acquire_calls;
        const auto initial_releases = fake.release_calls;
        {
            jl::ref borrowed = owner;
            jl::ref copied = borrowed;
            jl::ref moved = std::move(copied);
            jl::ref<const hardware_test::Buffer> immutable = moved;
            auto actual = immutable->describe();
            check(actual && actual->width == 3 && actual->height == 2 && actual->stride_pixels == 5,
                  "typed NDK description lost native dimensions or row padding");
            check(actual->usage.supports(hardware_test::Flag::cpu_write()) &&
                      actual->format == hardware_test::Format::rgba8_unorm(),
                  "typed NDK domain values did not roundtrip through explicit NDK encoding");
            check(fake.allocate_calls == initial_allocations && fake.acquire_calls == initial_acquires &&
                      fake.release_calls == initial_releases,
                  "native borrow allocated, retained, or released a native resource");
        }
        check(fake.release_calls == initial_releases && fake.live_buffers == 1,
              "borrowed facade destruction released native ownership");
        jl::ref snapshot = owner;
        {
            auto mapping = snapshot->lock_rgba8888({hardware_test::Flag::cpu_write()});
            check(mapping.has_value(), "typed NDK mapping failed");
            check(fake.acquire_calls == initial_acquires + 1 && mapping->stride_bytes() == 20 &&
                      mapping->bytes().size() == 40,
                  "typed NDK mapping failed to retain the bounded backend storage");
            jl::ref mapping_ref = *mapping;
            check(std::addressof(mapping_ref.get()) == std::addressof(*mapping),
                  "composite mapping ref did not use an ordinary object reference");
            owner = {};
            check(fake.live_buffers == 1 && snapshot->describe().has_value(),
                  "snapshot followed the emptied owner address instead of its live native identity");
            mapping_ref->bytes().back() = std::byte{0x29};
            auto moved_mapping = std::move(*mapping);
            check(mapping->bytes().empty() && moved_mapping.bytes().back() == std::byte{0x29},
                  "typed NDK mapping move lost storage or left a live-looking source view");
        }
        check(fake.live_buffers == 0 && fake.unlock_calls == 1 && fake.blocking_unlocks == 1,
              "typed NDK mapping destruction did not synchronously unlock and release once");
    }
    check(fake.allocate_calls == 1 && fake.acquire_calls == 1 && fake.release_calls == 2,
          "typed NDK ownership added native operations beyond allocation and the real mapping retain");
}

void native_typed_fence_and_error_domains() noexcept {
    reset();
    const auto description = native_typed_description();
    {
        auto buffer = hardware_test::Buffer::allocate(description);
        check(buffer.has_value(), "typed NDK fence fixture allocation failed");
        auto mapping = buffer->lock_rgba8888({hardware_test::Flag::cpu_write()});
        check(mapping.has_value(), "typed NDK fence fixture mapping failed");
        const int output = descriptor();
        fake.release_fence = output;
        auto fence = mapping->unlock();
        check(fence && fence->has_fence() && mapping->bytes().empty(),
              "typed NDK unlock lost its fence or retained mapped storage");
        {
            jl::ref borrowed_fence = *fence;
            jl::ref<const hardware_test::Fence> copied = borrowed_fence;
            check(copied->has_fence() && !is_closed(output), "typed NDK fence borrow changed ownership");
        }
        check(!is_closed(output), "borrowed typed NDK fence destructor closed the native descriptor");
        {
            auto next_mapping = buffer->lock_rgba8888({hardware_test::Flag::cpu_write()}, *fence);
            check(next_mapping && fake.last_acquire_fence == output && !is_closed(output),
                  "typed NDK acquire fence was not passed through as a borrowed backend fence");
        }
        std::optional<hardware_test::Fence> retained;
        retained.emplace(std::move(*fence));
        check(!fence->has_fence() && retained->has_fence(), "typed NDK fence move did not transfer ownership");
        retained.reset();
        check(is_closed(output), "typed NDK fence destruction did not release the backend descriptor");

        auto denied = buffer->lock_rgba8888({hardware_test::Flag::gpu_sampled()});
        check(!denied && denied.error().code == jl::backend::ndk::ErrorCode::invalid_argument(),
              "invalid typed NDK mapping usage did not return its own error domain");
        auto failed_mapping = buffer->lock_rgba8888({hardware_test::Flag::cpu_write()});
        check(failed_mapping.has_value(), "typed NDK failure fixture mapping failed");
        const int failed_output = descriptor();
        fake.release_fence = failed_output;
        fake.unlock_error = -EIO;
        auto failed_fence = failed_mapping->unlock();
        check(!failed_fence && failed_fence.error().native_code == -EIO &&
                  failed_fence.error().code == jl::backend::ndk::ErrorCode::platform_error(),
              "typed NDK error conversion lost semantic code or native status");
        check(is_closed(failed_output) && failed_mapping->bytes().empty(),
              "typed NDK error path leaked an output fence or left mapped storage usable");
    }
    check(fake.live_buffers == 0 && fake.unlock_calls == 3,
          "typed NDK fence/error cleanup leaked or unlocked twice");
    fake.unlock_error = 0;
    const auto before = fake.allocate_calls;
    auto invalid = description;
    invalid.width = 0;
    const auto rejected = hardware_test::Buffer::allocate(invalid);
    check(!rejected && rejected.error().code == jl::backend::ndk::ErrorCode::invalid_argument() &&
              fake.allocate_calls == before,
          "invalid typed NDK dimensions reached the native allocator");
    fake.allocate_error = -ENOMEM;
    auto failed = hardware_test::Buffer::allocate(description);
    check(!failed && failed.error().native_code == -ENOMEM &&
              failed.error().code == jl::backend::ndk::ErrorCode::platform_error(),
          "typed NDK allocation lost the backend error code or native allocation status");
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
    native_typed_resource_borrowing_and_mapping();
    native_typed_fence_and_error_domains();
    std::printf("Hardware buffer ownership and mapping: %d checks passed\n", checks);
    return 0;
}
