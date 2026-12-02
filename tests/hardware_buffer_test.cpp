#include <javaless/ndk/hardware_buffer.hpp>

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <optional>
#include <exception>
#include <utility>
#include <vector>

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
    auto allocated = javaless::ndk::HardwareBuffer::allocate(rgba_description());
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
        auto buffer = javaless::ndk::HardwareBuffer::allocate(rgba_description());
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
    auto allocation = javaless::ndk::HardwareBuffer::allocate(rgba_description());
    check(!allocation && allocation.error().native_code == -ENOMEM,
          "allocation error did not preserve the native status");
    fake.allocate_error = 0;
    {
        auto buffer = javaless::ndk::HardwareBuffer::allocate(rgba_description());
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
        auto buffer = javaless::ndk::HardwareBuffer::allocate(rgba_description());
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE),
              "non-CPU mapping usage was accepted");
        check(!buffer->lock_rgba8888(0), "empty mapping usage was accepted");
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN),
              "read-only lock exposed a writable mapping");
        buffer->native_handle()->description.layers = 2;
        auto layered = buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
        check(!layered && layered.error().code == javaless::ndk::ErrorCode::not_supported,
              "multiple layers were treated as a flat image");
        buffer->native_handle()->description.layers = 1;
        buffer->native_handle()->description.format = 0x21;
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN),
              "non-RGBA buffer was treated as RGBA8888");
    }
    fake.forced_stride = 2;
    {
        auto buffer = javaless::ndk::HardwareBuffer::allocate(rgba_description());
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN),
              "stride narrower than visible pixels was accepted");
    }
    check(fake.lock_calls == 0, "invalid descriptions reached the NDK lock call");
    javaless::ndk::HardwareBuffer empty;
    check(!empty.description() && !empty.lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN),
          "empty owner allowed buffer access");
}

void move_assignment_releases_previous_resources() noexcept {
    reset();
    {
        auto first = javaless::ndk::HardwareBuffer::allocate(rgba_description());
        auto second = javaless::ndk::HardwareBuffer::allocate(rgba_description());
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
        auto first = javaless::ndk::SyncFence::adopt(old_descriptor);
        auto second = javaless::ndk::SyncFence::adopt(new_descriptor);
        first = std::move(second);
        check(is_closed(old_descriptor) && !is_closed(new_descriptor),
              "fence assignment did not replace ownership correctly");
        check(second.native_handle() == -1, "moved-from fence retained ownership");
    }
    check(is_closed(new_descriptor), "fence destructor leaked its descriptor");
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
    std::printf("Hardware buffer ownership and mapping: %d checks passed\n", checks);
    return 0;
}
