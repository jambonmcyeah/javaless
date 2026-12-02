#include <javaless/backend/contracts.hpp>
#include <javaless/backend/hardware_buffer_types.hpp>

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

struct State {
    Types::Extent extent{3, 2};
    Types::Capabilities capabilities{Types::Capability::activity_lifecycle()};
    int redraws = 0;
    int finishes = 0;
};

struct Provider : Types {
    using State = semantic_test::State;
    [[nodiscard]] static Extent extent(jl::ref<const State> state) noexcept { return state->extent; }
    [[nodiscard]] static std::string_view package_name(jl::ref<const State>) noexcept { return "test.contract"; }
    [[nodiscard]] static Capabilities capabilities(jl::ref<const State> state) noexcept { return state->capabilities; }
    [[nodiscard]] static Status redraw(jl::ref<State> state) noexcept { ++state->redraws; return {}; }
    [[nodiscard]] static Status finish(jl::ref<State> state) noexcept { ++state->finishes; return {}; }
};
struct MissingFinish : Provider {
    using WrongSignature = void() noexcept;
    inline static WrongSignature* finish = nullptr;
};
struct WrongResult : Provider {
    using WrongSignature = bool(jl::ref<State>) noexcept;
    inline static WrongSignature* redraw = nullptr;
};
struct ThrowingOperation : Provider {
    // Type-only rejection fixture; no throwing function is implemented.
    using ThrowingSignature = Status(jl::ref<State>);
    inline static ThrowingSignature* redraw = nullptr;
};
struct WrongErrorDomain : Provider {
    using WrongSignature = jl::semantic::Status<FrontDomain>(jl::ref<State>) noexcept;
    inline static WrongSignature* redraw = nullptr;
};
struct FrontendDomainBackend : Provider { using Domain = FrontDomain; };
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

static_assert(jl::backend::ContextBackend<Provider>);
static_assert(!jl::backend::ContextBackend<MissingFinish>);
static_assert(!jl::backend::WindowBackend<WrongResult>);
static_assert(!jl::backend::WindowBackend<ThrowingOperation>);
static_assert(!jl::backend::WindowBackend<WrongErrorDomain>);
static_assert(!jl::backend::ContextBackend<FrontendDomainBackend>);
static_assert(!jl::backend::ContextBackend<int>);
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
    State state;
    check(Provider::redraw(state).has_value() && Provider::finish(state).has_value() &&
          state.redraws == 1 && state.finishes == 1,
          "the accepted static backend contract operates on borrowed state");
}
} // namespace

int main() noexcept {
    error_mapping();
    value_mapping();
    std::printf("Semantic contracts: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
