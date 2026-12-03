#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>
#include <javaless/core/result.hpp>

#include <array>
#include <cstdio>
#include <string>
#include <type_traits>
#include <utility>

namespace semantic_test {
struct NativeDomain {};
struct ProviderTag {};
struct OtherProviderTag {};
struct SwappedErrorDomain {};
using FrontDomain = jl::semantic::FrontendDomain<ProviderTag>;
using OtherFrontDomain = jl::semantic::FrontendDomain<OtherProviderTag>;
using Types = jl::backend::ContextTypes<NativeDomain>;

// Signature-only fixtures model compile-time contracts. They neither implement
// platform services nor report success for an unavailable operation.
template<class DomainTag>
struct WindowView {
    using Domain = DomainTag;
    void release() noexcept;
    jl::semantic::Extent<Domain> extent() const noexcept;
    jl::semantic::Status<Domain> redraw() const noexcept;
};

template<class DomainTag, class WindowType = WindowView<DomainTag>>
struct ContextView {
    using Domain = DomainTag;
    using Window = WindowType;
    void release() noexcept;
    Window window() const noexcept;
    jl::semantic::Status<Domain> finish() const noexcept;
    std::string_view package_name() const noexcept;
    jl::semantic::Capabilities<Domain> capabilities() const noexcept;
};

struct MissingFinish : ContextView<NativeDomain> {
    jl::semantic::Status<NativeDomain> finish() const noexcept = delete;
};
struct WrongResult : WindowView<NativeDomain> {
    bool redraw() const noexcept;
};
struct ThrowingOperation : WindowView<NativeDomain> {
    // Deliberately incompatible declaration; no throwing body exists.
    jl::semantic::Status<NativeDomain> redraw() const noexcept(false);
};
struct WrongErrorDomain : WindowView<NativeDomain> {
    jl::semantic::Status<FrontDomain> redraw() const noexcept;
};
struct MutableOnlyOperation : WindowView<NativeDomain> {
    jl::semantic::Status<NativeDomain> redraw() noexcept;
};
struct MissingRelease : WindowView<NativeDomain> {
    void release() noexcept = delete;
};

template<class DomainTag>
struct FenceView {
    using Domain = DomainTag;
    void release() noexcept;
    bool has_fence() const noexcept;
};

template<class DomainTag, class FenceType = FenceView<DomainTag>>
struct MappingView {
    using Domain = DomainTag;
    using Fence = FenceType;
    void release() noexcept;
    std::span<std::byte> bytes() const noexcept;
    std::size_t stride_bytes() const noexcept;
    jl::semantic::Result<Domain, jl::owned<Fence>> unlock() noexcept;
};

template<class DomainTag, class MappingType = MappingView<DomainTag>>
struct BufferView {
    using Domain = DomainTag;
    using Mapping = MappingType;
    using Fence = typename Mapping::Fence;
    void release() noexcept;
    static jl::semantic::Result<Domain, jl::owned<BufferView>> allocate(
        const jl::semantic::HardwareBufferDescription<Domain>&) noexcept;
    jl::semantic::Result<Domain, jl::semantic::HardwareBufferDescription<Domain>> describe() const noexcept;
    jl::semantic::Result<Domain, jl::owned<Mapping>> lock_rgba8888(
        jl::semantic::HardwareBufferUsage<Domain>, std::optional<Fence>) const noexcept;
};

struct BorrowedAllocation : BufferView<NativeDomain> {
    static jl::semantic::Result<Domain, BorrowedAllocation> allocate(
        const jl::semantic::HardwareBufferDescription<Domain>&) noexcept;
};

template<class View>
struct ReaderView {
    using Domain = typename View::Domain;
    using Error = jl::semantic::ParcelError<Domain>;
    explicit ReaderView(View) noexcept;
    std::int32_t position() const noexcept;
    std::int32_t size() const noexcept;
    std::expected<void, Error> set_position(std::int32_t) noexcept;
    std::expected<void, Error> skip_bytes(std::int64_t) noexcept;
    std::expected<std::int32_t, Error> read_i32() noexcept;
    std::expected<std::int64_t, Error> read_i64() noexcept;
    std::expected<bool, Error> read_bool() noexcept;
    std::expected<float, Error> read_float() noexcept;
    std::expected<double, Error> read_double() noexcept;
    std::expected<std::optional<std::string>, Error> read_string(std::size_t) noexcept;
};

template<class View>
struct WriterView {
    using Domain = typename View::Domain;
    using Error = jl::semantic::ParcelError<Domain>;
    explicit WriterView(View) noexcept;
    std::int32_t position() const noexcept;
    std::int32_t size() const noexcept;
    std::expected<void, Error> set_position(std::int32_t) noexcept;
    std::expected<void, Error> write_i32(std::int32_t) noexcept;
    std::expected<void, Error> write_i64(std::int64_t) noexcept;
    std::expected<void, Error> write_bool(bool) noexcept;
    std::expected<void, Error> write_float(float) noexcept;
    std::expected<void, Error> write_double(double) noexcept;
    std::expected<void, Error> write_string(std::optional<std::string_view>, std::size_t) noexcept;
};

template<class DomainTag, bool HasReader = true, bool HasWriter = true>
struct ParcelView {
    using Domain = DomainTag;
    using Error = jl::semantic::ParcelError<Domain>;
    using Reader = std::conditional_t<HasReader, ReaderView<ParcelView>, int>;
    using Writer = std::conditional_t<HasWriter, WriterView<ParcelView>, int>;
    void release() noexcept;
    static std::expected<jl::owned<ParcelView>, Error> create() noexcept;
    static std::expected<jl::owned<ParcelView>, Error> from_bytes(std::span<const std::uint8_t>) noexcept;
};

template<class ContextType = void, class BufferType = void, class ParcelType = void>
struct Provider {
    using Context = ContextType;
    using HardwareBuffer = BufferType;
    using Parcel = ParcelType;
};

using CompleteProvider = Provider<ContextView<NativeDomain>, BufferView<NativeDomain>, ParcelView<NativeDomain>>;
using ContextOnly = Provider<ContextView<NativeDomain>>;
using HardwareOnly = Provider<void, BufferView<NativeDomain>>;
using ParcelOnly = Provider<void, void, ParcelView<NativeDomain>>;
struct IncompleteProvider { using Context = void; };
} // namespace semantic_test

namespace jl::semantic {
template<>
struct ErrorCodes<semantic_test::SwappedErrorDomain> {
    class [[clang::trivial_abi]] Code final {
    public:
        [[nodiscard]] static constexpr Code invalid_argument() noexcept { return Code(Value::invalid_argument); }
        [[nodiscard]] static constexpr Code invalid_state() noexcept { return Code(Value::invalid_state); }
        [[nodiscard]] static constexpr Code not_supported() noexcept { return Code(Value::not_supported); }
        [[nodiscard]] static constexpr Code permission_denied() noexcept { return Code(Value::permission_denied); }
        [[nodiscard]] static constexpr Code platform_error() noexcept { return Code(Value::platform_error); }
        friend constexpr bool operator==(Code, Code) noexcept = default;
    private:
        friend struct detail::ErrorCodeAccess;
        // Equal ordinal sets deliberately assign different semantic meanings.
        enum class Value { invalid_state, invalid_argument, not_supported, permission_denied, platform_error, count };
        explicit constexpr Code(Value value) noexcept : value_(value) {}
        Value value_;
    };
};
} // namespace jl::semantic

namespace {
using namespace semantic_test;
using FrontCode = jl::semantic::ErrorCode<FrontDomain>;
using NativeCode = jl::semantic::ErrorCode<NativeDomain>;
using FrontCapability = jl::semantic::Capability<FrontDomain>;
using NativeCapability = jl::semantic::Capability<NativeDomain>;
using FrontFormat = jl::semantic::HardwareBufferFormat<FrontDomain>;
using NativeFormat = jl::semantic::HardwareBufferFormat<NativeDomain>;
using FrontFlag = jl::semantic::HardwareBufferUsageFlag<FrontDomain>;
using NativeFlag = jl::semantic::HardwareBufferUsageFlag<NativeDomain>;

template<class T>
concept IntegerCastable = requires(T value) { static_cast<int>(value); };

static_assert(jl::backend::Context<ContextView<NativeDomain>>);
static_assert(jl::backend::Window<WindowView<NativeDomain>>);
static_assert(!jl::backend::Context<MissingFinish>);
static_assert(!jl::backend::Window<WrongResult>);
static_assert(!jl::backend::Window<ThrowingOperation>);
static_assert(!jl::backend::Window<WrongErrorDomain>);
static_assert(!jl::backend::Window<MutableOnlyOperation>);
static_assert(!jl::backend::Window<MissingRelease>);
static_assert(!jl::backend::Context<ContextView<FrontDomain>>);
static_assert(!jl::backend::Context<ContextView<NativeDomain, WindowView<FrontDomain>>>);
static_assert(!jl::backend::Context<int>);
static_assert(!jl::backend::Context<void>);
static_assert(jl::backend::HardwareBuffer<BufferView<NativeDomain>>);
static_assert(!jl::backend::HardwareBuffer<BufferView<FrontDomain>>);
static_assert(!jl::backend::HardwareBuffer<BorrowedAllocation>);
static_assert(!jl::backend::HardwareBuffer<BufferView<NativeDomain, MappingView<FrontDomain>>>);
static_assert(!jl::backend::RgbaMapping<MappingView<NativeDomain, FenceView<FrontDomain>>>);
static_assert(jl::backend::Parcel<ParcelView<NativeDomain>>);
static_assert(!jl::backend::Parcel<ParcelView<FrontDomain>>);
static_assert(jl::backend::Backend<CompleteProvider>);
static_assert(jl::backend::Backend<Provider<>>);
static_assert(std::same_as<jl::DefaultBackend, contract_selection::Provider>);
static_assert(jl::backend::Backend<jl::DefaultBackend>);
static_assert(!jl::backend::ContextProvider<jl::DefaultBackend>);
static_assert(!jl::backend::HardwareBufferProvider<jl::DefaultBackend>);
static_assert(!jl::backend::ParcelProvider<jl::DefaultBackend>);
static_assert(jl::backend::Backend<ContextOnly> && jl::backend::ContextProvider<ContextOnly>);
static_assert(jl::backend::Backend<HardwareOnly> && jl::backend::HardwareBufferProvider<HardwareOnly>);
static_assert(jl::backend::Backend<ParcelOnly> && jl::backend::ParcelProvider<ParcelOnly>);
static_assert(!jl::backend::ContextProvider<HardwareOnly>);
static_assert(!jl::backend::HardwareBufferProvider<ParcelOnly>);
static_assert(!jl::backend::ParcelProvider<ContextOnly>);
static_assert(!jl::backend::Backend<IncompleteProvider>);
static_assert(!jl::backend::Backend<int>);
static_assert(!jl::backend::Backend<void>);
static_assert(!jl::backend::Backend<Provider<int>>);
static_assert(!jl::backend::Backend<Provider<void, int>>);
static_assert(!jl::backend::Backend<Provider<void, void, int>>);
static_assert(!jl::backend::Backend<Provider<void, void, ParcelView<NativeDomain, false>>>);
static_assert(!jl::backend::Backend<Provider<void, void, ParcelView<NativeDomain, true, false>>>);
static_assert(std::same_as<jl::Result<int>, std::expected<int, jl::Error>>);
static_assert(!jl::semantic::error_codes_correspond<SwappedErrorDomain, FrontDomain>());
static_assert(jl::semantic::error_codes_correspond<NativeDomain, FrontDomain>());
static_assert(jl::semantic::capabilities_correspond<NativeDomain, FrontDomain>());
static_assert(jl::semantic::hardware_buffer_codes_correspond<NativeDomain, FrontDomain>());
static_assert(!std::same_as<FrontCode, NativeCode>);
static_assert(!std::same_as<jl::semantic::Error<FrontDomain>, jl::semantic::Error<NativeDomain>>);
static_assert(!std::same_as<jl::semantic::Error<FrontDomain>, jl::semantic::Error<OtherFrontDomain>>);
static_assert(!std::same_as<jl::semantic::Extent<FrontDomain>, jl::semantic::Extent<NativeDomain>>);
static_assert(!std::same_as<jl::semantic::Capabilities<FrontDomain>, jl::semantic::Capabilities<NativeDomain>>);
static_assert(!std::is_enum_v<FrontCode> && !std::is_enum_v<FrontCapability>);
static_assert(!std::is_default_constructible_v<FrontCode> && !std::is_default_constructible_v<FrontCapability>);
static_assert(!std::is_constructible_v<FrontCode, int> && !std::is_constructible_v<FrontCapability, int>);
static_assert(!IntegerCastable<FrontCode> && !IntegerCastable<FrontCapability>);
static_assert(!std::is_default_constructible_v<FrontFormat> && !std::is_default_constructible_v<FrontFlag>);
static_assert(!std::is_constructible_v<FrontFormat, int> && !std::is_constructible_v<FrontFlag, int>);
static_assert(!IntegerCastable<FrontFormat> && !IntegerCastable<FrontFlag>);
static_assert(!std::is_constructible_v<jl::semantic::HardwareBufferUsage<FrontDomain>, unsigned>);
static_assert(std::is_trivially_copyable_v<FrontCode> && std::is_trivially_copyable_v<FrontCapability>);
constexpr auto runtime_factory = &FrontCode::invalid_argument;
static_assert(runtime_factory() == FrontCode::invalid_argument());
static_assert(jl::semantic::map_error_code<FrontDomain, NativeDomain>(NativeCode::platform_error()) ==
              FrontCode::platform_error());

int checks = 0;
int failures = 0;
void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", description); }
}

void error_mapping() noexcept {
    constexpr std::array pairs{
        std::pair{NativeCode::invalid_argument(), FrontCode::invalid_argument()},
        std::pair{NativeCode::invalid_state(), FrontCode::invalid_state()},
        std::pair{NativeCode::not_supported(), FrontCode::not_supported()},
        std::pair{NativeCode::permission_denied(), FrontCode::permission_denied()},
        std::pair{NativeCode::platform_error(), FrontCode::platform_error()},
    };
    for (const auto& [native_code, front_code] : pairs) {
        jl::semantic::Error<NativeDomain> native{native_code, std::string(128, 'x'), 73};
        const char* storage = native.message.data();
        auto mapped = jl::semantic::map_error<FrontDomain>(std::move(native));
        check(mapped.code == front_code && mapped.native_code == 73 && mapped.message.size() == 128,
              "named errors preserve meaning and diagnostics");
        check(mapped.message.data() == storage, "mapping moves existing diagnostic storage");
    }
    check(jl::semantic::map_status<FrontDomain>(jl::semantic::Status<NativeDomain>{}).has_value(),
          "successful status stays successful");
    jl::semantic::Status<NativeDomain> failure = std::unexpected(
        jl::semantic::Error<NativeDomain>{NativeCode::permission_denied(), "denied", 19});
    auto mapped = jl::semantic::map_status<FrontDomain>(std::move(failure));
    check(!mapped && mapped.error().code == FrontCode::permission_denied() &&
          mapped.error().message == "denied" && mapped.error().native_code == 19,
          "failed status preserves its error payload");
}

void value_mapping() noexcept {
    const auto extent = jl::semantic::map_extent<FrontDomain>(jl::semantic::Extent<NativeDomain>{8, 6});
    check(extent.width == 8 && extent.height == 6, "extent values preserve dimensions");
    jl::semantic::Capabilities<NativeDomain> native_caps{NativeCapability::software_window(), NativeCapability::keyboard()};
    auto caps = jl::semantic::map_capabilities<FrontDomain>(native_caps);
    check(caps.supports(FrontCapability::software_window()) && caps.supports(FrontCapability::keyboard()) &&
          !caps.supports(FrontCapability::vulkan()), "capability mapping preserves the supported set");
    caps.set(FrontCapability::vulkan());
    check(!native_caps.supports(NativeCapability::vulkan()), "mapped capability storage does not alias its source");
    jl::semantic::HardwareBufferUsage<NativeDomain> native_usage{NativeFlag::cpu_write(), NativeFlag::gpu_sampled()};
    auto usage = jl::semantic::map_hardware_buffer_usage<FrontDomain>(native_usage);
    check(usage.supports(FrontFlag::cpu_write()) && usage.supports(FrontFlag::gpu_sampled()) &&
          !usage.supports(FrontFlag::cpu_read()), "buffer usage preserves the named flag set");
    usage.set(FrontFlag::cpu_read());
    check(!native_usage.supports(NativeFlag::cpu_read()), "mapped buffer usage does not alias its source");
    const auto descriptor = jl::semantic::map_hardware_buffer_description<FrontDomain>(
        jl::semantic::HardwareBufferDescription<NativeDomain>{3, 2, 1, NativeFormat::rgba8_unorm(), native_usage, 5});
    check(descriptor.width == 3 && descriptor.height == 2 && descriptor.layers == 1 &&
          descriptor.stride_pixels == 5 && descriptor.format == FrontFormat::rgba8_unorm() &&
          descriptor.usage.supports(FrontFlag::cpu_write()), "buffer descriptor fields cross the domain intact");

}

void parcel_mapping() noexcept {
    using Native = jl::semantic::ParcelErrorCode<NativeDomain>;
    using Front = jl::semantic::ParcelErrorCode<FrontDomain>;
    static_assert(jl::semantic::parcel_codes_correspond<NativeDomain, FrontDomain>());
    static_assert(!std::is_default_constructible_v<Front>);
    static_assert(!std::is_constructible_v<Front, int> && !IntegerCastable<Front>);
    static_assert(!std::same_as<Native, Front>);
    constexpr std::array pairs{
        std::pair{Native::null_parcel(), Front::null_parcel()},
        std::pair{Native::invalid_argument(), Front::invalid_argument()},
        std::pair{Native::out_of_bounds(), Front::out_of_bounds()},
        std::pair{Native::data_changed(), Front::data_changed()},
        std::pair{Native::invalid_data(), Front::invalid_data()},
        std::pair{Native::allocation_limit(), Front::allocation_limit()},
        std::pair{Native::native_failure(), Front::native_failure()},
    };
    for (const auto& [native_code, front_code] : pairs) {
        jl::semantic::ParcelError<NativeDomain> native{native_code, -19, 12, "parcel fixture"};
        const auto mapped = jl::semantic::map_parcel_error<FrontDomain>(native);
        check(mapped.code == front_code && mapped.native_status == -19 && mapped.position == 12 &&
              mapped.detail == native.detail && mapped.message() == "parcel fixture",
              "Parcel error mapping preserves named code, cursor and static diagnostic");
    }
    using NativeResult = std::expected<int, jl::semantic::ParcelError<NativeDomain>>;
    const auto success = jl::semantic::map_parcel_result<FrontDomain>(NativeResult{17});
    check(success && *success == 17, "Parcel success mapping preserves the payload");
    const auto failure = jl::semantic::map_parcel_result<FrontDomain>(NativeResult{
        std::unexpected(jl::semantic::ParcelError<NativeDomain>{Native::out_of_bounds(), -22, 3, nullptr})});
    check(!failure && failure.error().code == Front::out_of_bounds() &&
          failure.error().position == 3 && failure.error().message().empty(),
          "Parcel failure mapping preserves cursor and supports an empty diagnostic");
}
} // namespace

int main() noexcept {
    error_mapping();
    value_mapping();
    parcel_mapping();
    std::printf("Backend contracts: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
