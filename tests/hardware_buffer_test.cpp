#include <backend/contracts/backend.hpp>
#include <backend/ndk/hardware/hardware_buffer.hpp>
#include <sdk/hardware/hardware_buffer.hpp>
#include "tests/backends/hardware/fixture.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <exception>
#include <expected>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace hardware_test {
struct Provider { using HardwareBuffer = backend::ndk::hardware::HardwareBuffer; };
using Component = Provider::HardwareBuffer;
using Buffer = sdk::hardware::HardwareBuffer<Provider>;
using Mapping = Buffer::Mapping;
using Fence = Buffer::Fence;
using Code = Component::Status;
using Format = Component::Format;
using Usage = Component::Usage;
using Flag = Component::UsageFlag;
using Access = Component::CpuAccess;
using Fixture = hardware_fixture::HardwareBuffer;

struct MissingUnlock : Fixture::Mapping { void unlock() noexcept = delete; };
struct WrongErrorResult : Fixture::Mapping {
    std::expected<core::owned<Fixture::Fence>, int> unlock() noexcept;
};
struct ThrowingOperation : Fixture::Mapping {
    std::expected<core::owned<Fixture::Fence>, Fixture::Status> unlock() noexcept(false);
};
struct MissingRelease : Fixture::Fence { void release() noexcept = delete; };
struct ThrowingRelease : Fixture::Fence { void release() noexcept(false); };
struct NontrivialView : Fixture::Fence { ~NontrivialView() noexcept {} };
struct WrongFenceResult {
    void release() noexcept {}
    [[nodiscard]] int has_fence() const noexcept { return 0; }
};
template<class T> concept ExposesNativeOwner = requires(const T& value) { value.native_handle(); };
template<class T> concept ExposesBackend = requires(const T& value) { value.backend(); };
template<class T> concept ExposesFormatAlias = requires { typename T::Format; };
template<class T> concept ExposesFlagAlias = requires { typename T::Flag; };
template<class T> concept ExposesStatusAlias = requires { typename T::Status; };
template<class T> concept AcceptsRawDescription = requires(AHardwareBuffer_Desc value) { T::allocate(value); };
template<class T> concept AcceptsRawUsage = requires(const T& value) { value.lock(std::uint64_t{0}, -1); };

static_assert(backend::contracts::hardware::HardwareBuffer::Provider<Provider>);
static_assert(backend::contracts::Backend<Provider>);
static_assert(!backend::contracts::hardware::HardwareBuffer::Mapping<MissingUnlock, Fixture>);
static_assert(!backend::contracts::hardware::HardwareBuffer::Mapping<WrongErrorResult, Fixture>);
static_assert(!backend::contracts::hardware::HardwareBuffer::Mapping<ThrowingOperation, Fixture>);
static_assert(!backend::contracts::hardware::HardwareBuffer::Fence<MissingRelease>);
static_assert(!backend::contracts::hardware::HardwareBuffer::Fence<ThrowingRelease>);
static_assert(!backend::contracts::hardware::HardwareBuffer::Fence<NontrivialView>);
static_assert(!backend::contracts::hardware::HardwareBuffer::Fence<WrongFenceResult>);
static_assert(backend::contracts::ClosedCode<Code> && backend::contracts::ClosedCode<Format>);
static_assert(backend::contracts::ClosedCode<Flag> && backend::contracts::ClosedCode<Access>);
static_assert(!std::is_constructible_v<Usage, std::uint64_t>);
static_assert(core::Reference<Buffer> && core::Reference<Mapping> && core::Reference<Fence>);
static_assert(sizeof(Buffer) == sizeof(AHardwareBuffer*));
static_assert(sizeof(Fence) == sizeof(int));
static_assert(sizeof(core::owned<Buffer>) == sizeof(Buffer));
static_assert(sizeof(core::owned<Mapping>) == sizeof(Mapping));
static_assert(std::is_copy_constructible_v<core::owned<Buffer>>);
static_assert(std::is_copy_assignable_v<core::owned<Buffer>>);
static_assert(!std::is_copy_constructible_v<core::owned<Fence>>);
static_assert(!std::is_copy_constructible_v<core::owned<Mapping>>);
static_assert(!ExposesBackend<Buffer> && !ExposesNativeOwner<Buffer>);
static_assert(!ExposesFormatAlias<Buffer::Configuration> && !ExposesFormatAlias<Component::Description>);
static_assert(!ExposesFlagAlias<Usage> && !ExposesStatusAlias<Component::Mapping>);
static_assert(!AcceptsRawDescription<Component::Buffer> && !AcceptsRawUsage<Component::Buffer>);
static_assert(std::same_as<decltype(Buffer::Error::code), Component::Status>);
static_assert(std::same_as<decltype(Buffer::Configuration::format), Component::Format>);
static_assert(std::same_as<decltype(Buffer::Configuration::usage), Component::Usage>);
static_assert(std::same_as<decltype(Buffer::MappingConfiguration::read), Component::CpuAccess>);
static_assert(std::same_as<typename decltype(std::declval<Buffer>().description())::value_type, Component::Description>);
static_assert(std::same_as<typename decltype(std::declval<Mapping>().unlock())::value_type, core::owned<Fence>>);
using FixtureBuffer = sdk::hardware::HardwareBuffer<hardware_fixture::Provider>;
static_assert(core::Reference<FixtureBuffer> && core::Reference<FixtureBuffer::Mapping>);
static_assert(sizeof(FixtureBuffer) == sizeof(Fixture::Buffer) && sizeof(FixtureBuffer) > sizeof(void*));
static_assert(!std::is_copy_constructible_v<core::owned<FixtureBuffer>>);
static_assert(std::same_as<decltype(FixtureBuffer::Error::code), Fixture::Status>);
static_assert(sizeof(Fixture::Format) > sizeof(Format));
static_assert(sizeof(Fixture::Usage) > sizeof(Usage));
} // namespace hardware_test

using Native = backend::ndk::hardware::HardwareBuffer;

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
    bool null_allocation = false;
    bool allocation_error_with_output = false;
    std::optional<std::uint32_t> forced_stride;
    std::optional<AHardwareBuffer_Desc> described_override;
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
Native::Usage cpu_write_usage() noexcept {
    Native::Usage usage;
    usage.set_cpu_write(Native::CpuAccess::often());
    return usage;
}
std::expected<core::owned<Native::Buffer>, Native::Status> native_allocation() noexcept {
    auto usage = cpu_write_usage();
    usage.set_cpu_read(Native::CpuAccess::often());
    return Native::Buffer::allocate(3, 2, 1, Native::Format::rgba8_unorm(), usage);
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

auto native_buffer() noexcept -> core::owned<Native::Buffer> {
    auto result = native_allocation();
    check(result.has_value(), "native allocation failed");
    return std::move(*result);
}
auto native_mapping(Native::Buffer buffer) noexcept -> core::owned<Native::Mapping> {
    auto result = buffer.lock(Native::CpuAccess::often(), Native::CpuAccess::often(), std::nullopt);
    check(result.has_value(), "native mapping failed");
    return std::move(*result);
}

void owner_and_mapping_lifetimes() noexcept {
    reset();
    auto allocated = native_allocation();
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
        check(mapping->valid() && mapping->address() == buffer->native_handle()->storage.data(),
            "native lock did not return the platform mapping address");
        auto mapping_view = mapping.get();
        auto copied = mapping_view;
        static_cast<std::byte*>(copied.address())[39] = std::byte{0x5a};
        check(fake.acquire_calls == 1 && fake.unlock_calls == 0,
            "mapping view copies changed the retained reference");
        buffer.reset();
        check(fake.live_buffers == 1, "mapping lost storage when buffer owner reset");
        auto moved = std::move(mapping);
        check(mapping->address() == nullptr && static_cast<std::byte*>(moved->address())[39] == std::byte{0x5a},
            "owner move did not clear source or preserve mapped data");
    }
    check(fake.live_buffers == 0 && fake.unlock_calls == 1 && fake.blocking_unlocks == 1,
        "mapping cleanup did not synchronously unlock and release exactly once");
    Native::Mapping empty_mapping;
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
        check(fence->native_handle() == output && mapping->address() == nullptr,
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
        auto fence = Native::Fence::adopt(output);
        auto raw = fence.detach();
        raw.release();
        raw.release();
        check(is_closed(output) && !raw.has_fence(), "explicit view release did not close and invalidate");
    }
}

void errors_release_resources() noexcept {
    reset();
    fake.allocate_error = -ENOMEM;
    auto allocation = native_allocation();
    check(!allocation && allocation.error().native_code() == -ENOMEM, "allocation error lost native status");
    fake.allocate_error = 0;
    {
        auto buffer = native_buffer();
        fake.lock_error = -EACCES;
        auto denied = buffer->lock(Native::CpuAccess::none(), Native::CpuAccess::often(), std::nullopt);
        check(!denied && denied.error().native_code() == -EACCES, "lock failure lost native status");
        check(buffer->native_handle()->references == 1 && fake.unlock_calls == 0,
            "failed lock leaked a reference or unlocked an unacquired mapping");
        fake.lock_error = 0;
        fake.null_mapping = true;
        check(!buffer->lock(Native::CpuAccess::none(), Native::CpuAccess::often(), std::nullopt), "null mapping was accepted");
        check(fake.unlock_calls == 1 && buffer->native_handle()->references == 1,
            "null mapping was not unlocked and released");
        fake.null_mapping = false;
        auto mapped = native_mapping(buffer.get());
        const int output = descriptor();
        fake.release_fence = output;
        fake.unlock_error = -EIO;
        auto failed = mapped.detach().unlock();
        check(!failed && failed.error().native_code() == -EIO, "unlock error lost native status");
        check(is_closed(output) && mapped->address() == nullptr,
            "failed unlock leaked a fence or left owner access active");
    }
    check(fake.live_buffers == 0 && fake.unlock_calls == 2,
        "error cleanup leaked storage or unlocked twice");
}

void native_categories_and_statuses() noexcept {
    reset();
    {
        auto buffer = native_buffer();
        constexpr auto unknown_format = std::uint32_t{0x7130};
        constexpr auto unknown_usage = (std::uint64_t{1} << 42) | AHARDWAREBUFFER_USAGE_CPU_READ_RARELY |
            AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN;
        buffer->native_handle()->description.format = unknown_format;
        buffer->native_handle()->description.usage = unknown_usage;
        auto reported = buffer->description();
        check(reported && reported->format != Native::Format::rgba8_unorm(), "unknown format was remapped");
        check(reported->usage.cpu_read() == Native::CpuAccess::rarely() &&
              reported->usage.cpu_write() == Native::CpuAccess::often(), "CPU frequencies were collapsed");
        auto roundtrip = Native::Buffer::allocate(reported->width, reported->height, reported->layers,
            reported->format, reported->usage);
        check(roundtrip && roundtrip->get().native_handle()->description.format == unknown_format &&
              roundtrip->get().native_handle()->description.usage == unknown_usage,
              "typed description did not preserve unknown native categories");
        auto usage = reported->usage;
        usage.set_cpu_read(Native::CpuAccess::often());
        usage.set_cpu_read(Native::CpuAccess::rarely());
        usage.set_cpu_write(Native::CpuAccess::none());
        usage.set(Native::UsageFlag::vendor_19());
        auto changed = Native::Buffer::allocate(3, 2, 1, Native::Format::blob(), usage);
        check(changed && changed->get().native_handle()->description.format == AHARDWAREBUFFER_FORMAT_BLOB,
              "typed native allocation discarded a non-RGBA format");
        check(changed->get().native_handle()->description.usage ==
            ((std::uint64_t{1} << 42) | AHARDWAREBUFFER_USAGE_CPU_READ_RARELY | AHARDWAREBUFFER_USAGE_VENDOR_19),
            "CPU setter damaged independent flags or retained an old frequency");
    }
    Native::Buffer empty;
    check(!empty.description() && !empty.lock(Native::CpuAccess::none(), Native::CpuAccess::often(), std::nullopt),
          "empty native view reached a nonnull NDK operation");
    empty.release();
    fake.allocate_error = -12345;
    auto unknown = native_allocation();
    check(!unknown && unknown.error().native_code() == -12345, "unknown native allocation status was remapped");
    fake.allocation_error_with_output = true;
    auto partial = native_allocation();
    check(!partial && fake.live_buffers == 0 && fake.release_calls > 0,
          "failed allocation leaked a returned ownership obligation");
    fake.allocate_error = 0;
    fake.allocation_error_with_output = false;
    fake.null_allocation = true;
    auto missing = native_allocation();
    check(!missing && missing.error() == Native::Status::bad_address() && fake.live_buffers == 0,
          "successful native allocation accepted a null handle");
}

core::owned<Native::Buffer>* reentrant_destination = nullptr;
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
        check(fake.unlock_calls == 1 && right->address() == nullptr,
            "mapping owner move-assignment did not release previous mapping");
    }
    check(fake.unlock_calls == 2 && fake.live_buffers == 0,
        "mapping owner moves did not release each mapping exactly once");
    const int old_fd = descriptor();
    const int new_fd = descriptor();
    {
        auto left = Native::Fence::adopt(old_fd);
        auto right = Native::Fence::adopt(new_fd);
        left = std::move(right);
        check(is_closed(old_fd) && !is_closed(new_fd) && !right->has_fence(),
            "fence owner move-assignment did not transfer ownership");
    }
    check(is_closed(new_fd), "fence owner cleanup leaked descriptor");
}

hardware_test::Buffer::Configuration frontend_configuration() noexcept {
    auto usage = cpu_write_usage();
    usage.set_cpu_read(Native::CpuAccess::often());
    return {.width = 3, .height = 2, .layers = 1,
        .format = hardware_test::Format::rgba8_unorm(), .usage = usage};
}
void frontend_views_and_lifetimes() noexcept {
    reset();
    auto result = hardware_test::Buffer::allocate(frontend_configuration());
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
        check(actual->usage.cpu_write() == hardware_test::Access::often() &&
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
        auto result_mapping = snapshot.lock_rgba8888({.read = Native::CpuAccess::often()});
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
        auto result = hardware_test::Buffer::allocate(frontend_configuration());
        check(result.has_value(), "frontend fence fixture allocation failed");
        auto buffer = std::move(*result);
        auto result_mapping = buffer->lock_rgba8888();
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
            auto next = buffer->lock_rgba8888({}, copied);
            check(next && fake.last_acquire_fence == output && !is_closed(output),
                "frontend acquire fence was not borrowed correctly");
        }
        check(!is_closed(output), "frontend fence view destruction closed the descriptor");
        fence.reset();
        check(is_closed(output), "frontend fence owner did not close the descriptor");
        auto denied = buffer->lock_rgba8888({.write = hardware_test::Access::none()});
        check(!denied && denied.error().code == hardware_test::Code::invalid_argument(),
            "mapping error did not preserve the component error code");
        auto failed_mapping = buffer->lock_rgba8888();
        check(failed_mapping.has_value(), "frontend error mapping fixture failed");
        const int failed_output = descriptor();
        fake.release_fence = failed_output;
        fake.unlock_error = -EIO;
        auto failed = failed_mapping->detach().unlock();
        check(!failed && failed.error().code.native_code() == -EIO &&
            failed.error().code == hardware_test::Code::io_error(),
            "frontend conversion lost platform error semantics");
        check(is_closed(failed_output) && failed_mapping->get().bytes().empty(),
            "frontend failure leaked fence or mapping lifetime");
    }
    check(fake.live_buffers == 0 && fake.unlock_calls == 3,
        "frontend fence/error cleanup leaked or unlocked twice");
    fake.unlock_error = 0;
    fake.allocate_error = -ENOMEM;
    const auto failed = hardware_test::Buffer::allocate(frontend_configuration());
    check(!failed && failed.error().code.native_code() == -ENOMEM &&
        failed.error().code == hardware_test::Code::no_memory(),
        "frontend allocation lost native status or exported error code");
}

void frontend_image_bounds() noexcept {
    reset();
    {
        auto configuration = frontend_configuration();
        configuration.layers = 2;
        auto buffer = hardware_test::Buffer::allocate(configuration);
        auto layered = buffer->get().lock_rgba8888();
        check(!layered && layered.error().code == Native::Status::not_supported(),
              "multiple layers became one writable RGBA span");
        configuration.layers = 1;
        configuration.format = Native::Format::blob();
        auto other_format = hardware_test::Buffer::allocate(configuration);
        check(!other_format->get().lock_rgba8888(), "non-RGBA image was given an RGBA span");
    }
    fake.forced_stride = 2;
    {
        auto buffer = hardware_test::Buffer::allocate(frontend_configuration());
        check(!buffer->get().lock_rgba8888(), "stride narrower than width reached native lock");
    }
    check(fake.lock_calls == 0, "invalid RGBA layout reached native lock");
    hardware_test::Buffer empty;
    check(!empty.description() && !empty.lock_rgba8888(), "empty frontend view allowed access");
    empty.release();
    fake.forced_stride = std::nullopt;
    {
        auto buffer = hardware_test::Buffer::allocate(frontend_configuration());
        fake.described_override = AHardwareBuffer_Desc{
            .width = std::numeric_limits<std::uint32_t>::max(),
            .height = std::numeric_limits<std::uint32_t>::max(),
            .layers = 1, .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
            .usage = AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN,
            .stride = std::numeric_limits<std::uint32_t>::max(), .rfu0 = 0, .rfu1 = 0};
        auto overflow = buffer->get().lock_rgba8888();
        check(!overflow && overflow.error().code == Native::Status::overflow() && fake.lock_calls == 0,
              "unrepresentable native bounds reached lock or wrapped span size");
        fake.described_override->width = 0;
        auto zero = buffer->get().lock_rgba8888();
        check(!zero && zero.error().code == Native::Status::invalid_argument() && fake.lock_calls == 0,
              "zero native dimensions reached lock");
        fake.described_override.reset();
    }
}

void exported_value_types() noexcept {
    using H = hardware_fixture::HardwareBuffer;
    const auto before = H::status_factory_calls;
    const auto factory = &H::Status::fixture_failure;
    const auto value = factory();
    check(H::status_factory_calls == before + 1 && value.native_code() == 8447,
          "runtime backend status factory was remapped or forced into constant evaluation");
    H::Usage usage{H::UsageFlag::gpu_sampled()};
    usage.set_cpu_read(H::CpuAccess::rarely());
    usage = usage | H::Usage{H::UsageFlag::composer_overlay()};
    check(usage.supports(H::UsageFlag::gpu_sampled()) && usage.supports(H::UsageFlag::composer_overlay()) &&
          usage.cpu_read() == H::CpuAccess::rarely() && usage.cpu_write() == H::CpuAccess::none(),
          "frontend vocabulary assumed native ordinals or bit positions");
    usage.set(H::UsageFlag::gpu_sampled(), false);
    check(!usage.supports(H::UsageFlag::gpu_sampled()) && usage.supports(H::UsageFlag::composer_overlay()),
          "usage mutation damaged an unrelated backend flag");
}

void frontend_validation_precedes_backend_calls() noexcept {
    using H = hardware_fixture::HardwareBuffer;
    using Buffer = hardware_test::FixtureBuffer;
    auto& counts = H::counts;
    check(counts.live_storage == 0, "validation fixture retained previous storage");
    counts = {};
    Buffer::Configuration configuration{.width = 3, .height = 2};
    configuration.usage.set_cpu_write(H::CpuAccess::rarely());
    for (const auto field : {&Buffer::Configuration::width, &Buffer::Configuration::height,
                             &Buffer::Configuration::layers}) {
        auto invalid = configuration;
        invalid.*field = 0;
        const auto before = H::status_factory_calls;
        const auto result = Buffer::allocate(invalid);
        const auto after = H::status_factory_calls;
        check(!result && result.error().code == H::Status::invalid_argument() && counts.allocations == 0 &&
              result.error().operation == "validate buffer dimensions", "invalid dimensions reached the native allocator");
        check(after == before + 1, "dimension validation did not call the selected runtime status factory");
    }
    auto larger = configuration;
    larger.width = 9;
    counts.allocation_failure = H::Status::fixture_failure();
    auto platform_limit = Buffer::allocate(larger);
    check(!platform_limit && platform_limit.error().code == *counts.allocation_failure && counts.allocations == 1,
          "frontend imposed an invented maximum or replaced backend-specific allocation status");
    counts.allocation_failure.reset();
    auto allocated = Buffer::allocate(configuration);
    check(allocated.has_value(), "validation fixture allocation failed");
    auto owner = std::move(*allocated);
    auto read_only = owner->lock_rgba8888({.read = H::CpuAccess::rarely(), .write = H::CpuAccess::none()});
    check(!read_only && read_only.error().code == H::Status::invalid_argument() && counts.locks == 0,
          "read-only request produced a writable span or reached native lock");
    auto unallocated_read = owner->lock_rgba8888({.read = H::CpuAccess::often()});
    check(!unallocated_read && unallocated_read.error().code == H::Status::invalid_argument() && counts.locks == 0,
          "CPU read access missing from allocation reached native lock");
    auto valid = owner->lock_rgba8888();
    check(valid && counts.locks == 1, "rarely allocated write access rejected an often access hint");
    valid->reset();
    configuration.usage.set_cpu_write(H::CpuAccess::none());
    configuration.usage.set_cpu_read(H::CpuAccess::often());
    auto gpu_only = Buffer::allocate(configuration);
    auto unwritable = gpu_only->get().lock_rgba8888();
    check(!unwritable && unwritable.error().code == H::Status::invalid_argument() && counts.locks == 1,
          "allocation without CPU write access reached writable native lock");
    configuration.usage.set_cpu_write(H::CpuAccess::often());
    auto read_write = Buffer::allocate(configuration);
    auto both = read_write->get().lock_rgba8888({.read = H::CpuAccess::rarely(), .write = H::CpuAccess::rarely()});
    check(both && counts.locks == 2 && counts.last_read == H::CpuAccess::rarely() &&
          counts.last_write == H::CpuAccess::rarely(), "frontend changed the selected CPU access values");
}

void native_allocation_retains_native_validation() noexcept {
    reset();
    fake.allocate_error = -12345;
    const auto native = Native::Buffer::allocate(0, 2, 1, Native::Format::rgba8_unorm(), cpu_write_usage());
    check(!native && native.error().native_code() == -12345 && fake.allocate_calls == 1,
          "native primitive replaced platform validation or unknown failure");
    auto configuration = frontend_configuration();
    configuration.width = 0;
    const auto rejected = hardware_test::Buffer::allocate(configuration);
    check(!rejected && rejected.error().code == Native::Status::invalid_argument() && fake.allocate_calls == 1 &&
          rejected.error().operation == "validate buffer dimensions", "frontend preflight reached native allocation");
    fake.allocate_error = 0;
    auto buffer = hardware_test::Buffer::allocate(frontend_configuration());
    fake.described_override = AHardwareBuffer_Desc{.width = 3, .height = 2, .layers = 1,
        .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM, .usage = std::uint64_t{1} << 4,
        .stride = 5, .rfu0 = 0, .rfu1 = 0};
    auto unknown_write = buffer->get().description();
    check(unknown_write && unknown_write->usage.cpu_write() != Native::CpuAccess::none() &&
          unknown_write->usage.cpu_write() != Native::CpuAccess::rarely() &&
          unknown_write->usage.cpu_write() != Native::CpuAccess::often(), "unknown native CPU category was remapped");
    auto unsupported = buffer->get().lock_rgba8888();
    check(!unsupported && unsupported.error().code == Native::Status::invalid_argument() && fake.lock_calls == 0,
          "unknown CPU category was guessed to permit a writable span");
    auto requested = buffer->get().lock_rgba8888({.write = unknown_write->usage.cpu_write()});
    check(!requested && requested.error().code == Native::Status::invalid_argument() && fake.lock_calls == 0,
          "unknown requested CPU category reached native lock");
    fake.described_override.reset();
    auto native_usage = cpu_write_usage();
    native_usage.set_cpu_read(Native::CpuAccess::often());
    auto native_buffer = Native::Buffer::allocate(3, 2, 1, Native::Format::rgba8_unorm(), native_usage);
    auto native_mapping = native_buffer->get().lock(Native::CpuAccess::rarely(), Native::CpuAccess::often(), std::nullopt);
    check(native_mapping && fake.last_lock_usage ==
          (AHARDWAREBUFFER_USAGE_CPU_READ_RARELY | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN),
          "native lock changed the requested read/write frequency masks");
}

void composite_backend_views() noexcept {
    using H = hardware_fixture::HardwareBuffer;
    using Buffer = hardware_test::FixtureBuffer;
    auto& counts = H::counts;
    check(counts.live_storage == 0, "fixture retained prior storage");
    counts = {};
    {
        Buffer::Configuration configuration{.width = 3, .height = 2};
        configuration.usage.set_cpu_write(H::CpuAccess::often());
        configuration.usage.set_cpu_read(H::CpuAccess::often());
        auto allocation = Buffer::allocate(configuration);
        check(allocation.has_value(), "composite backend allocation failed");
        auto owner = std::move(*allocation);
        const auto view = owner.get();
        {
            auto copied = view;
            auto moved = std::move(copied);
            const auto actual = moved.description();
            check(actual && actual->width == 3 && actual->stride_pixels == 3,
                  "two-field view lost its description");
            check(counts.retains == 0 && counts.releases == 0,
                  "ordinary view copies introduced ownership operations");
        }
        check(counts.releases == 0, "ordinary view destruction released storage");
        auto result = view.lock_rgba8888({.read = H::CpuAccess::often()});
        check(result.has_value(), "composite backend mapping failed");
        auto mapping = std::move(*result);
        auto alias = mapping.get();
        alias.bytes().front() = std::byte{0x71};
        check(mapping->bytes().front() == std::byte{0x71} && mapping->stride_bytes() == 12,
              "frontend did not derive checked span bounds from the declared description");
        auto fence_result = mapping.detach().unlock();
        check(fence_result.has_value(), "composite backend unlock failed");
        auto fence = std::move(*fence_result);
        check(fence->has_fence() && mapping->bytes().empty(), "composite unlock retained mapped access");
        auto retained = owner->lock_rgba8888({}, fence.get());
        check(retained && counts.observed_acquire_fence && fence->has_fence(),
              "composite fence view was not borrowed unchanged");
        owner.reset();
        check(counts.live_storage == 1 && retained->get().bytes().size() == 24,
              "mapping did not preserve storage after owner cleanup");
        auto moved = std::move(*retained);
        check(retained->get().bytes().empty() && moved->bytes().size() == 24,
              "composite mapping owner move changed storage identity");
    }
    check(counts.live_storage == 0 && counts.unmaps == 2 && counts.closed_fences == 1,
          "composite backend cleanup did not release each resource exactly once");
    Buffer::Configuration configuration{.width = 3, .height = 2};
    configuration.usage.set_cpu_write(H::CpuAccess::often());
    counts.allocation_failure = H::Status::fixture_failure();
    auto failed = Buffer::allocate(configuration);
    check(!failed && failed.error().code == *counts.allocation_failure &&
          failed.error().operation == "allocate buffer", "frontend replaced exact backend failure or lost operation context");
    counts.allocation_failure.reset();
    auto buffer = Buffer::allocate(configuration);
    counts.mapping_failure = H::Status::fixture_failure();
    auto failed_mapping = buffer->get().lock_rgba8888();
    check(!failed_mapping && failed_mapping.error().code == *counts.mapping_failure &&
          failed_mapping.error().code.native_code() == 8447, "frontend remapped unknown mapping failure");
    counts.mapping_failure.reset();
    counts.null_mapping = true;
    const auto before = counts.unmaps;
    auto missing_address = buffer->get().lock_rgba8888();
    check(!missing_address && missing_address.error().code == H::Status::bad_address() &&
          counts.unmaps == before + 1, "frontend null-address guard leaked a successful native lock");
    counts.null_mapping = false;
}
} // namespace
extern "C" {

int AHardwareBuffer_allocate(const AHardwareBuffer_Desc* description, AHardwareBuffer** output) noexcept {
    ++fake.allocate_calls;
    if (fake.null_allocation) return 0;
    if (fake.allocate_error != 0 && !fake.allocation_error_with_output) return fake.allocate_error;
    if (description->width == 0 || description->height == 0 || description->layers == 0) return -EINVAL;
    auto* buffer = new AHardwareBuffer;
    buffer->description = *description;
    buffer->description.stride = fake.forced_stride.value_or(description->width + 2);
    buffer->storage.resize(static_cast<std::size_t>(buffer->description.stride) *
                           buffer->description.height * 4);
    ++fake.live_buffers;
    *output = buffer;
    return fake.allocate_error;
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
    *description = fake.described_override.value_or(buffer->description);
}

int AHardwareBuffer_lock(AHardwareBuffer* buffer, std::uint64_t usage, std::int32_t fence,
                         const ARect*, void** address) noexcept {
    ++fake.lock_calls;
    fake.last_lock_usage = usage;
    fake.last_acquire_fence = fence;
    if (fake.lock_error != 0) return fake.lock_error;
    constexpr auto cpu_mask = AHARDWAREBUFFER_USAGE_CPU_READ_MASK | AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK;
    if (buffer->description.layers != 1 || (usage & ~cpu_mask) != 0 || usage == 0) return -EINVAL;
    if ((usage & AHARDWAREBUFFER_USAGE_CPU_READ_MASK) != 0 &&
        (buffer->description.usage & AHARDWAREBUFFER_USAGE_CPU_READ_MASK) == 0) return -EINVAL;
    if ((usage & AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK) != 0 &&
        (buffer->description.usage & AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK) == 0) return -EINVAL;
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
    native_categories_and_statuses();
    frontend_image_bounds();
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
