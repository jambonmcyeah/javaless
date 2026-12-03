#include <backend/contracts/backend.hpp>
#include <backend/ndk/hardware/hardware_buffer.hpp>
#include <sdk/hardware/hardware_buffer.hpp>

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <exception>
#include <expected>
#include <initializer_list>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace hardware_test {
template<backend::contracts::hardware::HardwareBufferProvider Provider>
using FrontError = typename Provider::HardwareBuffer::Error;
template<backend::contracts::hardware::HardwareBufferProvider Provider>
using FrontCode = decltype(Provider::HardwareBuffer::Error::code);
struct Provider : backend::DefaultBackend {
    using HardwareBuffer = backend::ndk::hardware::HardwareBuffer;
};
struct OtherProvider : Provider {};
struct HardwareOnlyProvider {
    using HardwareBuffer = backend::ndk::hardware::HardwareBuffer;
};
using Buffer = sdk::hardware::HardwareBuffer<Provider>;
using Mapping = sdk::hardware::RgbaMapping<Provider>;
using Fence = sdk::hardware::SyncFence<Provider>;
using Description = Provider::HardwareBuffer::Description;
using Format = decltype(Provider::HardwareBuffer::Description::format);
using Usage = Provider::HardwareBuffer::Usage;
using Flag = Provider::HardwareBuffer::Usage::Flag;

struct MissingUnlock : backend::ndk::hardware::RgbaMapping {
    backend::ndk::hardware::Result<core::owned<backend::ndk::hardware::SyncFence>> unlock() noexcept = delete;
};
struct WrongErrorResult : backend::ndk::hardware::RgbaMapping {
    std::expected<core::owned<backend::ndk::hardware::SyncFence>, int> unlock() noexcept;
};
struct ThrowingOperation : backend::ndk::hardware::RgbaMapping {
    using Signature = backend::ndk::hardware::Result<core::owned<backend::ndk::hardware::SyncFence>>();
    inline static Signature* unlock = nullptr;
};
struct MissingRelease : backend::ndk::hardware::SyncFence { void release() noexcept = delete; };
struct ThrowingRelease : backend::ndk::hardware::SyncFence {
    using Signature = void();
    inline static Signature* release = nullptr;
};
struct NontrivialView : backend::ndk::hardware::SyncFence { ~NontrivialView() noexcept {} };
struct WrongFenceResult {
    void release() noexcept { descriptor = -1; }
    [[nodiscard]] int has_fence() const noexcept { return descriptor >= 0; }
    int descriptor = -1;
};
enum class PlainErrorCode { invalid_argument, invalid_state, not_supported, permission_denied, platform_error };
template<class CodeValue>
struct InvalidError {
    using Code = CodeValue;
    Code code;
    std::string message;
    int native_code = 0;
};
// Every resource operation has the expected signature. Only the exported code
// family is invalid, so rejection cannot rely on an unrelated result mismatch.
template<class CodeValue>
struct InvalidCodeMapping {
    using Error = InvalidError<CodeValue>;
    using Fence = backend::ndk::hardware::SyncFence;
    void release() noexcept {}
    [[nodiscard]] std::span<std::byte> bytes() const noexcept { return {}; }
    [[nodiscard]] std::size_t stride_bytes() const noexcept { return 0; }
    [[nodiscard]] std::expected<core::owned<Fence>, Error> unlock() noexcept;
};
template<class T> concept ExposesNativeOwner = requires(const T& value) { value.native_handle(); };
template<class T> concept ExposesBackend = requires(const T& value) { value.backend(); };
} // namespace hardware_test

// A second backend has a two-field buffer view over heap-backed fixture storage.
// It proves that the generic frontend does not assume a single native identity,
// introduce ownership into view copies, or require reflection/borrowing hooks.
namespace metadata_backend {
// Actual exported values may have their own representation and runtime factory
// behavior. No nominal marker or ordinal map connects this backend to the NDK.
inline int code_factory_calls = 0;
class [[clang::trivial_abi]] Code {
public:
    [[nodiscard]] static constexpr Code invalid_argument() noexcept { return make(Value::invalid_argument); }
    [[nodiscard]] static constexpr Code invalid_state() noexcept { return make(Value::invalid_state); }
    [[nodiscard]] static constexpr Code not_supported() noexcept { return make(Value::not_supported); }
    [[nodiscard]] static constexpr Code permission_denied() noexcept { return make(Value::permission_denied); }
    [[nodiscard]] static constexpr Code platform_error() noexcept { return make(Value::platform_error); }
    friend constexpr bool operator==(Code, Code) noexcept = default;
private:
    enum class Value { platform_error, permission_denied, invalid_state, not_supported, invalid_argument };
    explicit constexpr Code(Value value) noexcept : value_(value) {}
    [[nodiscard]] static constexpr Code make(Value value) noexcept {
        if (!std::is_constant_evaluated()) ++code_factory_calls;
        return Code{value};
    }
    Value value_;
};
using Error = core::semantic::Error<Code>;
template<class T> using Result = std::expected<T, Error>;
class [[clang::trivial_abi]] Format {
public:
    [[nodiscard]] static constexpr Format rgba8_unorm() noexcept { return Format{Value::rgba8_unorm}; }
    friend constexpr bool operator==(Format, Format) noexcept = default;
private:
    enum class Value : std::uint64_t { reserved, rgba8_unorm };
    explicit constexpr Format(Value value) noexcept : value_(value) {}
    Value value_;
};
class Usage;
class [[clang::trivial_abi]] Flag {
public:
    [[nodiscard]] static constexpr Flag cpu_read() noexcept { return Flag{Value::cpu_read}; }
    [[nodiscard]] static constexpr Flag cpu_write() noexcept { return Flag{Value::cpu_write}; }
    [[nodiscard]] static constexpr Flag gpu_sampled() noexcept { return Flag{Value::gpu_sampled}; }
    friend constexpr bool operator==(Flag, Flag) noexcept = default;
private:
    friend class Usage;
    enum class Value { gpu_sampled, cpu_write, cpu_read };
    explicit constexpr Flag(Value value) noexcept : value_(value) {}
    Value value_;
};
class [[clang::trivial_abi]] Usage {
public:
    using Flag = metadata_backend::Flag;
    constexpr Usage() noexcept = default;
    constexpr Usage(std::initializer_list<Flag> flags) noexcept {
        for (const auto flag : flags) set(flag);
    }
    [[nodiscard]] constexpr bool supports(Flag flag) const noexcept { return (bits_ & mask(flag)) != 0; }
    constexpr void set(Flag flag, bool enabled = true) noexcept {
        bits_ = enabled ? bits_ | mask(flag) : bits_ & ~mask(flag);
    }
    friend constexpr Usage operator|(Usage left, Usage right) noexcept {
        Usage result;
        result.bits_ = left.bits_ | right.bits_;
        return result;
    }
    friend constexpr bool operator==(Usage, Usage) noexcept = default;
private:
    [[nodiscard]] static constexpr std::uint64_t mask(Flag flag) noexcept {
        return std::uint64_t{1} << static_cast<unsigned>(flag.value_);
    }
    std::uint64_t bits_ = 0;
};
using Description = core::semantic::HardwareBufferDescription<Format, Usage>;
struct Counts {
    int allocate_calls = 0;
    int lock_calls = 0;
    int live_storage = 0;
    int retains = 0;
    int releases = 0;
    int unmaps = 0;
    int closed_fences = 0;
    bool observed_acquire_fence = false;
} counts;
struct Storage {
    explicit Storage(Description value) noexcept : description(value),
        bytes(static_cast<std::size_t>(value.width) * value.height * 4) {
        description.stride_pixels = description.width;
        ++counts.live_storage;
    }
    ~Storage() noexcept { --counts.live_storage; }
    Storage(const Storage&) noexcept = delete;
    Storage& operator=(const Storage&) noexcept = delete;
    Description description;
    std::vector<std::byte> bytes;
    int references = 1;
    bool mapped = false;
};
void release(Storage* storage) noexcept {
    if (storage) {
        ++counts.releases;
        if (--storage->references == 0) delete storage;
    }
}
class Fence {
public:
    Fence() noexcept = default;
    explicit Fence(bool present) noexcept : present_(present) {}
    void release() noexcept {
        if (std::exchange(present_, false)) ++counts.closed_fences;
    }
    [[nodiscard]] bool has_fence() const noexcept { return present_; }
private:
    bool present_ = false;
};
class Mapping {
public:
    using Error = metadata_backend::Error;
    using Fence = metadata_backend::Fence;
    Mapping() noexcept = default;
    explicit Mapping(Storage* storage) noexcept : storage_(storage) {}
    void release() noexcept {
        auto* storage = std::exchange(storage_, nullptr);
        if (storage) {
            storage->mapped = false;
            ++counts.unmaps;
            metadata_backend::release(storage);
        }
    }
    [[nodiscard]] std::span<std::byte> bytes() const noexcept {
        return storage_ ? std::span<std::byte>(storage_->bytes) : std::span<std::byte>{};
    }
    [[nodiscard]] std::size_t stride_bytes() const noexcept {
        return storage_ ? static_cast<std::size_t>(storage_->description.width) * 4 : 0;
    }
    [[nodiscard]] Result<core::owned<Fence>> unlock() noexcept {
        if (!storage_) return std::unexpected(Error{Code::invalid_state(), "Mapping is closed"});
        release();
        return core::owned<Fence>::adopt(Fence{true});
    }
private:
    Storage* storage_ = nullptr;
};
class Buffer {
public:
    using Error = metadata_backend::Error;
    using Description = metadata_backend::Description;
    using Usage = metadata_backend::Usage;
    using Mapping = metadata_backend::Mapping;
    using Fence = metadata_backend::Fence;
    Buffer() noexcept = default;
    void release() noexcept {
        metadata_backend::release(std::exchange(storage_, nullptr));
        layout_ = 0;
    }
    [[nodiscard]] static Result<core::owned<Buffer>> allocate(const Description& description) noexcept {
        ++counts.allocate_calls;
        if (description.width == 0 || description.width > 8 || description.height == 0 ||
            description.height > 8 || description.layers != 1) {
            return std::unexpected(Error{Code::invalid_argument(), "Unsupported fixture dimensions"});
        }
        return core::owned<Buffer>::adopt(Buffer{new Storage(description)});
    }
    [[nodiscard]] Result<Description> describe() const noexcept {
        if (!storage_) return std::unexpected(Error{Code::invalid_state(), "Buffer is empty"});
        return storage_->description;
    }
    [[nodiscard]] Result<core::owned<Mapping>> lock_rgba8888(Usage usage,
        std::optional<Fence> acquire_fence) const noexcept {
        ++counts.lock_calls;
        if (!storage_) return std::unexpected(Error{Code::invalid_state(), "Buffer is empty"});
        if (!usage.supports(Flag::cpu_write()) || usage.supports(Flag::gpu_sampled())) {
            return std::unexpected(Error{Code::invalid_argument(), "A CPU write mapping is required"});
        }
        if (storage_->mapped) return std::unexpected(Error{Code::invalid_state(), "Already mapped"});
        counts.observed_acquire_fence = acquire_fence && acquire_fence->has_fence();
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
struct Provider {
    using HardwareBuffer = Buffer;
};
using FrontBuffer = sdk::hardware::HardwareBuffer<Provider>;
using FrontFence = sdk::hardware::SyncFence<Provider>;
using FrontMapping = sdk::hardware::RgbaMapping<Provider>;
static_assert(backend::contracts::hardware::HardwareBuffer<Buffer> && backend::contracts::Backend<Provider>);
static_assert(std::is_trivially_copyable_v<FrontBuffer> && std::is_trivially_destructible_v<FrontBuffer>);
static_assert(sizeof(FrontBuffer) == sizeof(Buffer) && sizeof(FrontBuffer) > sizeof(void*));
} // namespace metadata_backend

static_assert(backend::contracts::hardware::HardwareBufferProvider<hardware_test::Provider>);
static_assert(backend::contracts::Backend<hardware_test::HardwareOnlyProvider>);
static_assert(!backend::contracts::hardware::RgbaMapping<hardware_test::MissingUnlock>);
static_assert(!backend::contracts::hardware::RgbaMapping<hardware_test::WrongErrorResult>);
static_assert(!backend::contracts::hardware::RgbaMapping<hardware_test::ThrowingOperation>);
static_assert(!backend::contracts::hardware::SyncFence<hardware_test::MissingRelease>);
static_assert(!backend::contracts::hardware::SyncFence<hardware_test::ThrowingRelease>);
static_assert(!backend::contracts::hardware::SyncFence<hardware_test::NontrivialView>);
static_assert(!backend::contracts::hardware::SyncFence<hardware_test::WrongFenceResult>);
static_assert(!backend::contracts::hardware::RgbaMapping<hardware_test::InvalidCodeMapping<int>>);
static_assert(!backend::contracts::hardware::RgbaMapping<hardware_test::InvalidCodeMapping<hardware_test::PlainErrorCode>>);
static_assert(std::is_class_v<hardware_test::FrontCode<hardware_test::Provider>>);
static_assert(!std::is_default_constructible_v<hardware_test::FrontCode<hardware_test::Provider>>);
static_assert(!std::is_constructible_v<hardware_test::FrontCode<hardware_test::Provider>, int>);
static_assert(!std::is_convertible_v<hardware_test::FrontCode<hardware_test::Provider>, int>);
static_assert(noexcept(hardware_test::FrontCode<hardware_test::Provider>::platform_error()));
static_assert(std::is_same_v<decltype(hardware_test::FrontCode<hardware_test::Provider>::platform_error()),
    decltype(backend::ndk::hardware::HardwareBuffer::Error::code)>);
static_assert(std::is_trivially_copyable_v<hardware_test::Buffer>);
static_assert(std::is_trivially_copyable_v<hardware_test::Mapping>);
static_assert(std::is_trivially_copyable_v<hardware_test::Fence>);
static_assert(sizeof(hardware_test::Buffer) == sizeof(AHardwareBuffer*));
static_assert(sizeof(hardware_test::Fence) == sizeof(int));
static_assert(sizeof(core::owned<hardware_test::Buffer>) == sizeof(hardware_test::Buffer));
static_assert(sizeof(core::owned<hardware_test::Mapping>) == sizeof(hardware_test::Mapping));
static_assert(std::is_copy_constructible_v<core::owned<hardware_test::Buffer>>);
static_assert(std::is_copy_assignable_v<core::owned<hardware_test::Buffer>>);
static_assert(!std::is_copy_constructible_v<core::owned<hardware_test::Fence>>);
static_assert(!std::is_copy_constructible_v<core::owned<hardware_test::Mapping>>);
static_assert(!std::is_copy_constructible_v<core::owned<metadata_backend::FrontBuffer>>);
static_assert(!hardware_test::ExposesBackend<hardware_test::Buffer>);
static_assert(!hardware_test::ExposesNativeOwner<hardware_test::Buffer>);
static_assert(!std::is_default_constructible_v<hardware_test::Format>);
static_assert(!std::is_constructible_v<hardware_test::Format, int>);
static_assert(!std::is_convertible_v<hardware_test::Format, int>);
static_assert(!std::is_default_constructible_v<hardware_test::Flag>);
static_assert(!std::is_constructible_v<hardware_test::Flag, int>);
static_assert(!std::is_convertible_v<hardware_test::Flag, int>);
static_assert(!std::is_constructible_v<hardware_test::Usage, std::uint32_t>);
static_assert(std::is_same_v<hardware_test::Description, backend::ndk::hardware::HardwareBufferDescription>);
static_assert(std::is_same_v<hardware_test::Format, backend::ndk::hardware::HardwareBufferFormat>);
static_assert(std::is_same_v<hardware_test::Flag, backend::ndk::hardware::HardwareBufferUsageFlag>);
static_assert(std::is_same_v<hardware_test::Usage, backend::ndk::hardware::HardwareBufferUsage>);
static_assert(std::is_same_v<hardware_test::FrontError<hardware_test::Provider>, backend::ndk::hardware::Error>);
static_assert(std::is_same_v<hardware_test::FrontError<hardware_test::Provider>, hardware_test::FrontError<hardware_test::OtherProvider>>);
static_assert(std::is_same_v<typename decltype(std::declval<const hardware_test::Buffer&>().description())::error_type,
    hardware_test::FrontError<hardware_test::Provider>>);
static_assert(std::is_same_v<typename decltype(std::declval<hardware_test::Mapping>().unlock())::value_type,
    core::owned<hardware_test::Fence>>);
static_assert(std::is_same_v<typename decltype(std::declval<const metadata_backend::FrontBuffer&>().description())::value_type,
    metadata_backend::Description>);
static_assert(std::is_same_v<typename decltype(std::declval<const metadata_backend::FrontBuffer&>().description())::error_type,
    metadata_backend::Error>);
static_assert(std::is_same_v<metadata_backend::Provider::HardwareBuffer::Error, metadata_backend::Error>);
static_assert(std::is_same_v<decltype(metadata_backend::Provider::HardwareBuffer::Error::code), metadata_backend::Code>);
static_assert(std::is_same_v<metadata_backend::Provider::HardwareBuffer::Description, metadata_backend::Description>);
static_assert(std::is_same_v<decltype(metadata_backend::Provider::HardwareBuffer::Description::format), metadata_backend::Format>);
static_assert(std::is_same_v<metadata_backend::Provider::HardwareBuffer::Usage, metadata_backend::Usage>);
static_assert(std::is_same_v<metadata_backend::Provider::HardwareBuffer::Usage::Flag, metadata_backend::Flag>);
static_assert(sizeof(metadata_backend::Format) > sizeof(hardware_test::Format));
static_assert(sizeof(metadata_backend::Usage) > sizeof(hardware_test::Usage));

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
    void (*release_observer)(AHardwareBuffer*) noexcept = nullptr;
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

auto native_buffer() noexcept -> core::owned<backend::ndk::hardware::HardwareBuffer> {
    auto result = backend::ndk::hardware::HardwareBuffer::allocate(rgba_description());
    check(result.has_value(), "native allocation failed");
    return std::move(*result);
}
auto native_mapping(backend::ndk::hardware::HardwareBuffer buffer) noexcept -> core::owned<backend::ndk::hardware::RgbaMapping> {
    auto result = buffer.lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
    check(result.has_value(), "native mapping failed");
    return std::move(*result);
}

void owner_and_mapping_lifetimes() noexcept {
    reset();
    auto allocated = backend::ndk::hardware::HardwareBuffer::allocate(rgba_description());
    check(allocated.has_value(), "allocation failed");
    auto buffer = std::move(*allocated);
    check(!allocated->get().native_handle(), "moved-from owner retained a live buffer");
    {
        auto view = buffer.get();
        auto copied = view;
        auto moved = std::move(copied);
        check(view.native_handle() == moved.native_handle(), "view copy changed resource identity");
        check(fake.acquire_calls == 0 && fake.release_calls == 0,
            "view copying retained or released a resource");
    }
    check(fake.release_calls == 0, "view destruction released a resource");
    {
        auto mapping = native_mapping(buffer.get());
        check(mapping->stride_bytes() == 20 && mapping->bytes().size() == 40,
            "mapping did not preserve row padding");
        auto mapping_view = mapping.get();
        auto copied = mapping_view;
        copied.bytes().back() = std::byte{0x5a};
        check(fake.acquire_calls == 1 && fake.unlock_calls == 0,
            "mapping view copies changed the retained reference");
        buffer.reset();
        check(fake.live_buffers == 1, "mapping lost storage when buffer owner reset");
        auto moved = std::move(mapping);
        check(mapping->bytes().empty() && moved->bytes().back() == std::byte{0x5a},
            "owner move did not clear source or preserve mapped data");
    }
    check(fake.live_buffers == 0 && fake.unlock_calls == 1 && fake.blocking_unlocks == 1,
        "mapping cleanup did not synchronously unlock and release exactly once");
    backend::ndk::hardware::RgbaMapping empty_mapping;
    empty_mapping.release();
    empty_mapping.release();
    check(fake.unlock_calls == 1, "empty mapping release reached the native API");
}

void explicit_unlock_and_fence_transfer() noexcept {
    reset();
    {
        auto buffer = native_buffer();
        auto mapping = native_mapping(buffer.get());
        const int output = descriptor();
        fake.release_fence = output;
        auto result = mapping.detach().unlock();
        check(result.has_value(), "explicit unlock failed");
        auto fence = std::move(*result);
        check(fence->native_handle() == output && mapping->bytes().empty(),
            "unlock lost its fence or left the owner active");
        check(!mapping.detach().unlock(), "empty mapping allowed a second unlock");
        const auto view = fence.get();
        const auto copied = view;
        check(copied.native_handle() == output && !is_closed(output),
            "fence view copy changed ownership");
        const int transferred = fence.detach().detach_native_handle();
        check(transferred == output && !fence->has_fence() && !is_closed(output),
            "explicit native transfer closed or retained the descriptor");
        static_cast<void>(close(transferred));
    }
    check(fake.unlock_calls == 1 && fake.blocking_unlocks == 0 && fake.live_buffers == 0,
        "consumed mapping was unlocked twice or leaked its retained reference");
    const int output = descriptor();
    {
        auto fence = backend::ndk::hardware::SyncFence::adopt(output);
        auto raw = fence.detach();
        raw.release();
        raw.release();
        check(is_closed(output) && !raw.has_fence(), "explicit view release did not close and invalidate");
    }
}

void errors_release_resources() noexcept {
    reset();
    fake.allocate_error = -ENOMEM;
    auto allocation = backend::ndk::hardware::HardwareBuffer::allocate(rgba_description());
    check(!allocation && allocation.error().native_code == -ENOMEM, "allocation error lost native status");
    fake.allocate_error = 0;
    {
        auto buffer = native_buffer();
        fake.lock_error = -EACCES;
        auto denied = buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
        check(!denied && denied.error().native_code == -EACCES, "lock failure lost native status");
        check(buffer->native_handle()->references == 1 && fake.unlock_calls == 0,
            "failed lock leaked a reference or unlocked an unacquired mapping");
        fake.lock_error = 0;
        fake.null_mapping = true;
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN), "null mapping was accepted");
        check(fake.unlock_calls == 1 && buffer->native_handle()->references == 1,
            "null mapping was not unlocked and released");
        fake.null_mapping = false;
        auto mapped = native_mapping(buffer.get());
        const int output = descriptor();
        fake.release_fence = output;
        fake.unlock_error = -EIO;
        auto failed = mapped.detach().unlock();
        check(!failed && failed.error().native_code == -EIO, "unlock error lost native status");
        check(is_closed(output) && mapped->bytes().empty(),
            "failed unlock leaked a fence or left owner access active");
    }
    check(fake.live_buffers == 0 && fake.unlock_calls == 2,
        "error cleanup leaked storage or unlocked twice");
}

void format_and_usage_validation() noexcept {
    reset();
    {
        auto buffer = native_buffer();
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE), "non-CPU usage accepted");
        check(!buffer->lock_rgba8888(0), "empty mapping usage accepted");
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN), "read-only writable map accepted");
        buffer->native_handle()->description.layers = 2;
        auto layered = buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN);
        check(!layered && layered.error().code == backend::ndk::hardware::ErrorCode::not_supported(),
            "multiple layers were treated as a flat image");
        buffer->native_handle()->description.layers = 1;
        buffer->native_handle()->description.format = 0x21;
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN), "non-RGBA map accepted");
    }
    fake.forced_stride = 2;
    {
        auto buffer = native_buffer();
        check(!buffer->lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN), "too-small stride accepted");
    }
    check(fake.lock_calls == 0, "invalid formats reached native lock");
    backend::ndk::hardware::HardwareBuffer empty;
    check(!empty.description() && !empty.lock_rgba8888(AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN),
        "empty view allowed buffer access");
    empty.release();
}

core::owned<backend::ndk::hardware::HardwareBuffer>* reentrant_destination = nullptr;
AHardwareBuffer* reentrant_source = nullptr;

void observe_copy_cleanup(AHardwareBuffer* previous) noexcept {
    check(previous != reentrant_source, "copy cleanup released the incoming native identity");
    check(reentrant_destination->get().native_handle() == reentrant_source,
        "copy assignment did not publish the new identity before old cleanup");
    reentrant_destination->reset();
}

void owning_copy_and_assignment() noexcept {
    reset();
    {
        auto source = native_buffer();
        auto copy = source;
        check(fake.acquire_calls == 1 && source->native_handle()->references == 2,
            "owning copy did not retain exactly one reference");
        auto destination = native_buffer();
        const auto old_releases = fake.release_calls;
        destination = source;
        check(fake.live_buffers == 1 && fake.release_calls == old_releases + 1 &&
            source->native_handle()->references == 3,
            "owning copy assignment did not retain source and release destination");
        const auto before = fake.acquire_calls;
        auto* self = &destination;
        destination = *self;
        check(fake.acquire_calls == before, "direct self-assignment changed native ownership");
        copy = destination;
        check(copy->native_handle()->references == 3,
            "same-resource assignment released its source before retaining");
        source.reset();
        destination.reset();
        check(fake.live_buffers == 1 && copy->native_handle()->references == 1,
            "independent owning copies did not retain independent references");
    }
    check(fake.live_buffers == 0, "owning copies leaked buffer references");
    reset();
    {
        auto source = native_buffer();
        auto destination = native_buffer();
        reentrant_source = source->native_handle();
        reentrant_destination = &destination;
        fake.release_observer = observe_copy_cleanup;
        destination = source;
        check(!destination->native_handle() && source->native_handle()->references == 1,
            "copy assignment overwrote reentrant cleanup or retained a released reference");
        reentrant_destination = nullptr;
        reentrant_source = nullptr;
    }
    check(fake.live_buffers == 0, "reentrant copy assignment leaked a native reference");
    reset();
    {
        auto left_buffer = native_buffer();
        auto right_buffer = native_buffer();
        auto left = native_mapping(left_buffer.get());
        auto right = native_mapping(right_buffer.get());
        left = std::move(right);
        check(fake.unlock_calls == 1 && right->bytes().empty(),
            "mapping owner move-assignment did not release previous mapping");
    }
    check(fake.unlock_calls == 2 && fake.live_buffers == 0,
        "mapping owner moves did not release each mapping exactly once");
    const int old_fd = descriptor();
    const int new_fd = descriptor();
    {
        auto left = backend::ndk::hardware::SyncFence::adopt(old_fd);
        auto right = backend::ndk::hardware::SyncFence::adopt(new_fd);
        left = std::move(right);
        check(is_closed(old_fd) && !is_closed(new_fd) && !right->has_fence(),
            "fence owner move-assignment did not transfer ownership");
    }
    check(is_closed(new_fd), "fence owner cleanup leaked descriptor");
}

hardware_test::Description frontend_description() noexcept {
    return {.width = 3, .height = 2, .layers = 1,
        .format = hardware_test::Format::rgba8_unorm(),
        .usage = {hardware_test::Flag::cpu_write()}, .stride_pixels = 0};
}
void frontend_views_and_lifetimes() noexcept {
    reset();
    auto result = hardware_test::Buffer::allocate(frontend_description());
    check(result.has_value(), "frontend allocation failed");
    auto owner = std::move(*result);
    check(!result->get().description(), "moved-from frontend owner retained live state");
    {
        auto view = owner.get();
        auto copied = view;
        auto moved = std::move(copied);
        const auto actual = moved.description();
        check(actual && actual->width == 3 && actual->height == 2 && actual->stride_pixels == 5,
            "frontend view lost dimensions or row padding");
        check(actual->usage.supports(hardware_test::Flag::cpu_write()) &&
            actual->format == hardware_test::Format::rgba8_unorm(), "frontend exported values changed representation");
        check(fake.acquire_calls == 0 && fake.release_calls == 0,
            "frontend view copy changed backend ownership");
    }
    check(fake.release_calls == 0, "frontend view destruction released storage");
    auto copy = owner;
    check(fake.acquire_calls == 1, "frontend owning copy did not forward retain hook");
    copy = owner;
    check(fake.acquire_calls == 2 && fake.release_calls == 1,
        "frontend copy_assign hook did not preserve same-resource ownership");
    copy.reset();
    const auto snapshot = owner.get();
    {
        auto result_mapping = snapshot.lock_rgba8888({hardware_test::Flag::cpu_write()});
        check(result_mapping.has_value(), "frontend mapping failed");
        auto mapping = std::move(*result_mapping);
        check(mapping->stride_bytes() == 20 && mapping->bytes().size() == 40,
            "frontend mapping lost backend storage bounds");
        auto copied = mapping.get();
        copied.bytes().back() = std::byte{0x29};
        owner.reset();
        check(fake.live_buffers == 1 && snapshot.description().has_value(),
            "live retained mapping did not preserve borrowed native identity");
        auto moved = std::move(mapping);
        check(mapping->bytes().empty() && moved->bytes().back() == std::byte{0x29},
            "frontend mapping owner move did not transfer lifetime");
    }
    check(fake.live_buffers == 0 && fake.unlock_calls == 1 && fake.blocking_unlocks == 1,
        "frontend mapping cleanup leaked or unlocked twice");
}

void frontend_fences_and_errors() noexcept {
    reset();
    {
        auto result = hardware_test::Buffer::allocate(frontend_description());
        check(result.has_value(), "frontend fence fixture allocation failed");
        auto buffer = std::move(*result);
        auto result_mapping = buffer->lock_rgba8888({hardware_test::Flag::cpu_write()});
        check(result_mapping.has_value(), "frontend fence mapping failed");
        auto mapping = std::move(*result_mapping);
        const int output = descriptor();
        fake.release_fence = output;
        auto result_fence = mapping.detach().unlock();
        check(result_fence.has_value(), "frontend unlock failed");
        auto fence = std::move(*result_fence);
        {
            const auto borrowed = fence.get();
            const auto copied = borrowed;
            check(copied.has_fence() && !is_closed(output), "frontend fence view altered ownership");
            auto next = buffer->lock_rgba8888({hardware_test::Flag::cpu_write()}, copied);
            check(next && fake.last_acquire_fence == output && !is_closed(output),
                "frontend acquire fence was not borrowed correctly");
        }
        check(!is_closed(output), "frontend fence view destruction closed the descriptor");
        fence.reset();
        check(is_closed(output), "frontend fence owner did not close the descriptor");
        auto denied = buffer->lock_rgba8888({hardware_test::Flag::gpu_sampled()});
        check(!denied && denied.error().code == hardware_test::FrontCode<hardware_test::Provider>::invalid_argument(),
            "mapping error did not preserve the component error code");
        auto failed_mapping = buffer->lock_rgba8888({hardware_test::Flag::cpu_write()});
        check(failed_mapping.has_value(), "frontend error mapping fixture failed");
        const int failed_output = descriptor();
        fake.release_fence = failed_output;
        fake.unlock_error = -EIO;
        auto failed = failed_mapping->detach().unlock();
        check(!failed && failed.error().native_code == -EIO &&
            failed.error().code == hardware_test::FrontCode<hardware_test::Provider>::platform_error(),
            "frontend conversion lost platform error semantics");
        check(is_closed(failed_output) && failed_mapping->get().bytes().empty(),
            "frontend failure leaked fence or mapping lifetime");
    }
    check(fake.live_buffers == 0 && fake.unlock_calls == 3,
        "frontend fence/error cleanup leaked or unlocked twice");
    fake.unlock_error = 0;
    auto description = frontend_description();
    description.width = 0;
    const auto before = fake.allocate_calls;
    const auto rejected = hardware_test::Buffer::allocate(description);
    check(!rejected && rejected.error().code == hardware_test::FrontCode<hardware_test::Provider>::invalid_argument() &&
        fake.allocate_calls == before, "invalid frontend dimensions reached allocator");
    fake.allocate_error = -ENOMEM;
    const auto failed = hardware_test::Buffer::allocate(frontend_description());
    check(!failed && failed.error().native_code == -ENOMEM &&
        failed.error().code == hardware_test::FrontCode<hardware_test::Provider>::platform_error(),
        "frontend allocation lost native status or exported error code");
}

void exported_value_types() noexcept {
    using Provider = metadata_backend::Provider;
    using Code = decltype(Provider::HardwareBuffer::Error::code);
    using Usage = Provider::HardwareBuffer::Usage;
    using Flag = Provider::HardwareBuffer::Usage::Flag;
    const auto before = metadata_backend::code_factory_calls;
    constexpr auto factory = &Code::permission_denied;
    const auto value = factory();
    check(metadata_backend::code_factory_calls == before + 1,
        "exported code factory was not callable at runtime");
    check(value == metadata_backend::Code::permission_denied(),
        "selected factory result changed its backend code identity");
    Usage flags{Flag::cpu_read()};
    flags = flags | Usage{Flag::gpu_sampled()};
    check(flags.supports(Flag::cpu_read()) && flags.supports(Flag::gpu_sampled()) &&
        !flags.supports(Flag::cpu_write()), "custom backend usage representation was remapped");
    flags.set(Flag::cpu_read(), false);
    check(!flags.supports(Flag::cpu_read()) && flags.supports(Flag::gpu_sampled()),
        "exported usage mutation did not preserve the backend representation");
}

void frontend_validation_precedes_backend_calls() noexcept {
    using Provider = metadata_backend::Provider;
    using Code = decltype(Provider::HardwareBuffer::Error::code);
    using Flag = Provider::HardwareBuffer::Usage::Flag;
    auto& counts = metadata_backend::counts;
    check(counts.live_storage == 0, "validation fixture retained previous storage");
    counts = {};
    const Provider::HardwareBuffer::Description valid{.width = 3, .height = 2,
        .usage = {Flag::cpu_write()}};
    for (const auto field : {&metadata_backend::Description::width,
                             &metadata_backend::Description::height,
                             &metadata_backend::Description::layers}) {
        auto invalid = valid;
        invalid.*field = 0;
        const auto factory_calls = metadata_backend::code_factory_calls;
        const auto result = metadata_backend::FrontBuffer::allocate(invalid);
        const auto calls_after_validation = metadata_backend::code_factory_calls;
        check(!result && result.error().code == Code::invalid_argument() &&
                  result.error().native_code == 0 && counts.allocate_calls == 0,
              "invalid dimensions reached the backend or claimed a native failure");
        check(calls_after_validation == factory_calls + 1,
              "frontend validation did not use the backend's runtime code factory");
    }
    auto larger = valid;
    larger.width = 9;
    const auto unsupported = metadata_backend::FrontBuffer::allocate(larger);
    check(!unsupported && counts.allocate_calls == 1 &&
              unsupported.error().message == "Unsupported fixture dimensions",
          "frontend replaced backend-specific allocation policy");
    auto allocated = metadata_backend::FrontBuffer::allocate(valid);
    check(allocated.has_value(), "validation fixture allocation failed");
    auto owner = std::move(*allocated);
    for (const auto usage : {metadata_backend::Usage{},
                             metadata_backend::Usage{Flag::cpu_read()},
                             metadata_backend::Usage{Flag::cpu_write(), Flag::gpu_sampled()}}) {
        const auto result = owner->lock_rgba8888(usage);
        check(!result && result.error().code == Code::invalid_argument() &&
                  result.error().native_code == 0 && counts.lock_calls == 0,
              "invalid writable mapping usage reached the backend");
    }
    auto mapped = owner->lock_rgba8888({Flag::cpu_read(), Flag::cpu_write()});
    check(mapped.has_value() && counts.lock_calls == 1,
          "valid CPU usage did not reach the selected backend");
}

void native_allocation_retains_native_validation() noexcept {
    reset();
    auto description = frontend_description();
    description.width = 0;
    fake.allocate_error = -EINVAL;
    const auto result = backend::ndk::hardware::HardwareBuffer::allocate(description);
    check(!result && fake.allocate_calls == 1 && result.error().native_code == -EINVAL &&
              result.error().code == backend::ndk::hardware::ErrorCode::platform_error(),
          "direct native allocation did not preserve native validation and status");
    const auto rejected = hardware_test::Buffer::allocate(description);
    check(!rejected && fake.allocate_calls == 1 && rejected.error().native_code == 0 &&
              rejected.error().code == hardware_test::FrontCode<hardware_test::Provider>::invalid_argument(),
          "frontend allocation did not distinguish local validation from native failure");
}

void composite_backend_views() noexcept {
    using Provider = metadata_backend::Provider;
    using Buffer = metadata_backend::FrontBuffer;
    using Flag = Provider::HardwareBuffer::Usage::Flag;
    auto& counts = metadata_backend::counts;
    check(counts.live_storage == 0, "fixture retained prior storage");
    counts = {};
    {
        const Provider::HardwareBuffer::Description description{
            .width = 3, .height = 2, .layers = 1,
            .format = decltype(Provider::HardwareBuffer::Description::format)::rgba8_unorm(),
            .usage = {Flag::cpu_write()}, .stride_pixels = 0};
        auto allocation = Buffer::allocate(description);
        check(allocation.has_value(), "composite backend allocation failed");
        auto owner = std::move(*allocation);
        const auto view = owner.get();
        {
            auto copied = view;
            auto moved = std::move(copied);
            const auto actual = moved.description();
            check(actual && actual->width == 3 && actual->stride_pixels == 3,
                "two-field view lost its stored description");
            check(counts.retains == 0 && counts.releases == 0,
                "ordinary view copies introduced ownership operations");
        }
        check(counts.releases == 0, "ordinary view destruction released storage");
        auto result = view.lock_rgba8888({Flag::cpu_write()});
        check(result.has_value(), "composite backend mapping failed");
        auto mapping = std::move(*result);
        auto alias = mapping.get();
        alias.bytes().front() = std::byte{0x71};
        check(mapping->bytes().front() == std::byte{0x71} && mapping->stride_bytes() == 12,
            "mapping view did not alias retained bytes");
        auto fence_result = mapping.detach().unlock();
        check(fence_result.has_value(), "composite backend unlock failed");
        auto fence = std::move(*fence_result);
        check(fence->has_fence() && mapping->bytes().empty(), "composite unlock retained mapped access");
        auto retained = owner->lock_rgba8888({Flag::cpu_write()}, fence.get());
        check(retained && counts.observed_acquire_fence && fence->has_fence(),
            "composite fence view was not passed through unchanged");
        owner.reset();
        check(counts.live_storage == 1 && retained->get().bytes().size() == 24,
            "mapping did not preserve storage after owner cleanup");
        auto moved = std::move(*retained);
        check(retained->get().bytes().empty() && moved->bytes().size() == 24,
            "composite mapping owner move changed storage identity");
    }
    check(counts.live_storage == 0 && counts.unmaps == 2 && counts.closed_fences == 1,
        "composite backend cleanup did not release each resource exactly once");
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
    if (auto observer = std::exchange(fake.release_observer, nullptr)) observer(buffer);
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
    explicit_unlock_and_fence_transfer();
    errors_release_resources();
    format_and_usage_validation();
    owning_copy_and_assignment();
    frontend_views_and_lifetimes();
    frontend_fences_and_errors();
    exported_value_types();
    frontend_validation_precedes_backend_calls();
    native_allocation_retains_native_validation();
    composite_backend_views();
    std::printf("Hardware views and explicit owners: %d checks passed\n", checks);
    return 0;
}
