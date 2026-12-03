#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>
#include <javaless/core/result.hpp>
#include <javaless/graphics/hardware_buffer.hpp>

#include <array>
#include <cstdio>
#include <string>
#include <type_traits>
#include <utility>

namespace contract_test {

using DefaultError = jl::semantic::Error<>;
using DefaultParcelError = jl::semantic::ParcelError;

// An alternative real value representation, with factories that intentionally
// run at runtime. No domain marker or ordinal correspondence is involved.
class RuntimeCode final {
public:
    static inline int factory_calls = 0;
    static RuntimeCode invalid_argument() noexcept { return make(37); }
    static RuntimeCode invalid_state() noexcept { return make(8); }
    static RuntimeCode not_supported() noexcept { return make(113); }
    static RuntimeCode permission_denied() noexcept { return make(4); }
    static RuntimeCode platform_error() noexcept { return make(91); }
    friend bool operator==(RuntimeCode, RuntimeCode) noexcept = default;
private:
    explicit RuntimeCode(int representation) noexcept : representation_(representation) {}
    static RuntimeCode make(int representation) noexcept { ++factory_calls; return RuntimeCode(representation); }
    int representation_;
};
using AlternateError = jl::semantic::Error<RuntimeCode>;

// Deliberately incompatible external-value fixtures. No throwing body exists.
enum class RawCode { failure };
struct DefaultCode { friend bool operator==(DefaultCode, DefaultCode) noexcept = default; };
class IntegerConstructibleCode {
public:
    explicit IntegerConstructibleCode(unsigned long long) noexcept;
    friend bool operator==(IntegerConstructibleCode, IntegerConstructibleCode) noexcept = default;
};
class IntegerCastCode {
public:
    static IntegerCastCode failure() noexcept;
    explicit operator unsigned long long() const noexcept;
    friend bool operator==(IntegerCastCode, IntegerCastCode) noexcept = default;
private:
    explicit IntegerCastCode(int) noexcept;
};
template<bool WrongReturn, bool Throwing>
class FactoryFixture {
public:
    static FactoryFixture invalid_argument() noexcept;
    static FactoryFixture invalid_state() noexcept;
    static FactoryFixture not_supported() noexcept;
    static FactoryFixture permission_denied() noexcept;
    static std::conditional_t<WrongReturn, int, FactoryFixture> platform_error() noexcept(!Throwing);
    friend bool operator==(FactoryFixture, FactoryFixture) noexcept = default;
private:
    explicit FactoryFixture(int) noexcept;
};
struct ThrowingEquality {
    static ThrowingEquality failure() noexcept;
    friend bool operator==(ThrowingEquality, ThrowingEquality) noexcept(false);
private:
    explicit ThrowingEquality(int) noexcept;
};

// Signature-only views check the API shape without implementing fake services.
template<class ErrorValue = DefaultError>
struct WindowView {
    using Error = ErrorValue;
    using Extent = jl::semantic::Extent;
    void release() noexcept;
    Extent extent() const noexcept;
    std::expected<void, Error> redraw() const noexcept;
};
template<class ErrorValue = DefaultError, class WindowType = WindowView<ErrorValue>>
struct ContextView {
    using Error = ErrorValue;
    using Window = WindowType;
    using Capabilities = jl::semantic::Capabilities;
    void release() noexcept;
    Window window() const noexcept;
    std::expected<void, Error> finish() const noexcept;
    std::string_view package_name() const noexcept;
    Capabilities capabilities() const noexcept;
};
struct MissingFinish : ContextView<> { std::expected<void, Error> finish() const noexcept = delete; };
struct WrongResult : WindowView<> { bool redraw() const noexcept; };
struct ThrowingOperation : WindowView<> { std::expected<void, Error> redraw() const noexcept(false); };
struct WrongError : WindowView<> { std::expected<void, AlternateError> redraw() const noexcept; };
struct MutableOnlyOperation : WindowView<> { std::expected<void, Error> redraw() noexcept; };
struct MissingRelease : WindowView<> { void release() noexcept = delete; };

struct FenceView {
    void release() noexcept;
    bool has_fence() const noexcept;
};
template<class ErrorValue = DefaultError, class FenceType = FenceView>
struct MappingView {
    using Error = ErrorValue;
    using Fence = FenceType;
    void release() noexcept;
    std::span<std::byte> bytes() const noexcept;
    std::size_t stride_bytes() const noexcept;
    std::expected<jl::owned<Fence>, Error> unlock() noexcept;
};
template<class ErrorValue = DefaultError, class MappingType = MappingView<ErrorValue>,
         class DescriptionType = jl::semantic::HardwareBufferDescription<>>
struct BufferView {
    using Error = ErrorValue;
    using Description = DescriptionType;
    using Usage = typename Description::Usage;
    using Mapping = MappingType;
    using Fence = typename Mapping::Fence;
    void release() noexcept;
    static std::expected<jl::owned<BufferView>, Error> allocate(const Description&) noexcept;
    std::expected<Description, Error> describe() const noexcept;
    std::expected<jl::owned<Mapping>, Error> lock_rgba8888(Usage, std::optional<Fence>) const noexcept;
};
struct BorrowedAllocation : BufferView<> {
    static std::expected<BorrowedAllocation, Error> allocate(const Description&) noexcept;
};
struct WrongDescriptionFields : jl::semantic::HardwareBufferDescription<> { std::int64_t width = 0; };
struct WrongUsageAssociation : BufferView<> { using Usage = int; };

class BadFormat {
public:
    static int rgba8_unorm() noexcept;
    friend bool operator==(BadFormat, BadFormat) noexcept = default;
private:
    explicit BadFormat(int) noexcept;
};
class ThrowingFlag {
public:
    static ThrowingFlag cpu_read() noexcept;
    static ThrowingFlag cpu_write() noexcept(false);
    static ThrowingFlag gpu_sampled() noexcept;
    friend bool operator==(ThrowingFlag, ThrowingFlag) noexcept = default;
private:
    explicit ThrowingFlag(int) noexcept;
};

// Factories may return owned<Self> while Self is incomplete. All operations
// belong to this single view; missing either direction rejects the provider.
template<class ErrorValue = DefaultParcelError, bool HasReader = true, bool HasWriter = true>
struct ParcelView {
    using Error = ErrorValue;
    template<class V> using Result = std::expected<V, Error>;
    void release() noexcept;
    static Result<jl::owned<ParcelView>> create() noexcept;
    static Result<jl::owned<ParcelView>> from_bytes(std::span<const std::uint8_t>) noexcept;
    std::int32_t position() const noexcept;
    std::int32_t size() const noexcept;
    Result<void> set_position(std::int32_t) const noexcept;
    Result<void> skip_bytes(std::int64_t) const noexcept;
    Result<std::int32_t> read_i32() const noexcept requires HasReader;
    Result<std::int64_t> read_i64() const noexcept;
    Result<bool> read_bool() const noexcept;
    Result<float> read_float() const noexcept;
    Result<double> read_double() const noexcept;
    Result<std::optional<std::string>> read_string(std::size_t) const noexcept;
    Result<void> write_i32(std::int32_t) const noexcept requires HasWriter;
    Result<void> write_i64(std::int64_t) const noexcept;
    Result<void> write_bool(bool) const noexcept;
    Result<void> write_float(float) const noexcept;
    Result<void> write_double(double) const noexcept;
    Result<void> write_string(std::optional<std::string_view>, std::size_t) const noexcept;
    Result<std::optional<std::vector<std::int32_t>>> read_i32_array(std::size_t) const noexcept;
    Result<std::optional<std::vector<std::int64_t>>> read_i64_array(std::size_t) const noexcept;
    Result<std::optional<std::vector<float>>> read_float_array(std::size_t) const noexcept;
    Result<std::optional<std::vector<double>>> read_double_array(std::size_t) const noexcept;
    Result<std::optional<std::vector<std::int8_t>>> read_byte_array(std::size_t) const noexcept;
    Result<std::optional<std::vector<std::optional<std::string>>>> read_string_array(
        std::size_t, std::size_t, std::size_t) const noexcept;
    Result<void> write_i32_array(std::optional<std::span<const std::int32_t>>, std::size_t) const noexcept;
    Result<void> write_i64_array(std::optional<std::span<const std::int64_t>>, std::size_t) const noexcept;
    Result<void> write_float_array(std::optional<std::span<const float>>, std::size_t) const noexcept;
    Result<void> write_double_array(std::optional<std::span<const double>>, std::size_t) const noexcept;
    Result<void> write_byte_array(std::optional<std::span<const std::int8_t>>, std::size_t) const noexcept;
    Result<void> write_string_array(std::optional<std::span<const std::optional<std::string_view>>>,
        std::size_t, std::size_t, std::size_t) const noexcept;
};

struct CompleteProvider {
    using Context = ContextView<>;
    using HardwareBuffer = BufferView<>;
    using Parcel = ParcelView<>;
};
struct ContextOnly { using Context = ContextView<>; };
struct HardwareOnly { using HardwareBuffer = BufferView<>; };
struct ParcelOnly { using Parcel = ParcelView<>; };
struct EmptyProvider {};
struct PartlyInvalid : ContextOnly { using HardwareBuffer = int; };
struct InvalidContext { using Context = int; };
struct InvalidHardware { using HardwareBuffer = int; };
struct InvalidParcel { using Parcel = int; };
struct MissingReader { using Parcel = ParcelView<DefaultParcelError, false>; };
struct MissingWriter { using Parcel = ParcelView<DefaultParcelError, true, false>; };

// Probe the actual public declarations and exports, not only the underlying
// provider concept. A valid unrelated component must not satisfy these APIs.
template<class Provider>
concept HasHardwareViews = requires {
    typename jl::graphics::HardwareBuffer<Provider>;
    typename jl::graphics::RgbaMapping<Provider>;
    typename jl::graphics::SyncFence<Provider>;
};

template<class Provider>
concept HasHardwareValues = requires {
    typename jl::graphics::HardwareBufferError<Provider>;
    typename jl::graphics::HardwareBufferErrorCode<Provider>;
    typename jl::graphics::HardwareBufferDescription<Provider>;
    typename jl::graphics::HardwareBufferFormat<Provider>;
    typename jl::graphics::HardwareBufferUsage<Provider>;
    typename jl::graphics::HardwareBufferUsageFlag<Provider>;
};

static_assert(jl::backend::ClosedCode<jl::semantic::ErrorCode>);
static_assert(jl::backend::ErrorCode<jl::semantic::ErrorCode>);
static_assert(jl::backend::ErrorCode<RuntimeCode>);
static_assert(jl::backend::Error<DefaultError> && jl::backend::Error<AlternateError>);
static_assert(!jl::backend::ClosedCode<RawCode> && !jl::backend::ClosedCode<int>);
static_assert(!jl::backend::ClosedCode<DefaultCode>);
static_assert(!jl::backend::ClosedCode<IntegerConstructibleCode>);
static_assert(!jl::backend::ClosedCode<IntegerCastCode>);
static_assert(!jl::backend::ClosedCode<ThrowingEquality>);
static_assert(jl::backend::ClosedCode<FactoryFixture<true, false>>);
static_assert(jl::backend::ClosedCode<FactoryFixture<false, true>>);
static_assert(!jl::backend::ErrorCode<FactoryFixture<true, false>>);
static_assert(!jl::backend::ErrorCode<FactoryFixture<false, true>>);
static_assert(jl::backend::Capability<jl::semantic::Capability>);
static_assert(jl::backend::Capabilities<jl::semantic::Capabilities>);
static_assert(jl::backend::HardwareBufferFormat<jl::semantic::HardwareBufferFormat>);
static_assert(jl::backend::HardwareBufferUsageFlag<jl::semantic::HardwareBufferUsageFlag>);
static_assert(!jl::backend::HardwareBufferFormat<BadFormat>);
static_assert(!jl::backend::HardwareBufferUsageFlag<ThrowingFlag>);
static_assert(jl::backend::ParcelErrorCode<jl::semantic::ParcelErrorCode>);
static_assert(jl::backend::ParcelError<DefaultParcelError>);
static_assert(!jl::backend::ParcelError<DefaultError>);
static_assert(jl::backend::Window<WindowView<>> && jl::backend::Context<ContextView<>>);
static_assert(jl::backend::Context<ContextView<AlternateError>>);
static_assert(!jl::backend::Context<MissingFinish>);
static_assert(!jl::backend::Window<WrongResult> && !jl::backend::Window<ThrowingOperation>);
static_assert(!jl::backend::Window<WrongError> && !jl::backend::Window<MutableOnlyOperation>);
static_assert(!jl::backend::Window<MissingRelease>);
static_assert(!jl::backend::Context<ContextView<DefaultError, WindowView<AlternateError>>>);
static_assert(jl::backend::HardwareBuffer<BufferView<>>);
static_assert(jl::backend::HardwareBuffer<BufferView<AlternateError>>);
static_assert(!jl::backend::HardwareBuffer<BorrowedAllocation>);
static_assert(!jl::backend::HardwareBuffer<WrongUsageAssociation>);
static_assert(!jl::backend::HardwareBuffer<BufferView<DefaultError, MappingView<AlternateError>>>);
static_assert(!jl::backend::HardwareBufferDescription<WrongDescriptionFields>);
static_assert(jl::backend::Parcel<ParcelView<>>);
static_assert(!jl::backend::Parcel<ParcelView<DefaultError>>);
static_assert(jl::backend::Backend<CompleteProvider>);
static_assert(jl::backend::Backend<ContextOnly> && jl::backend::ContextProvider<ContextOnly>);
static_assert(jl::backend::Backend<HardwareOnly> && jl::backend::HardwareBufferProvider<HardwareOnly>);
static_assert(jl::backend::Backend<ParcelOnly> && jl::backend::ParcelProvider<ParcelOnly>);
static_assert(!jl::backend::ContextProvider<HardwareOnly>);
static_assert(!jl::backend::HardwareBufferProvider<ParcelOnly>);
static_assert(!jl::backend::ParcelProvider<ContextOnly>);
static_assert(!jl::backend::Backend<EmptyProvider>);
static_assert(!jl::backend::Backend<int> && !jl::backend::Backend<void>);
static_assert(!jl::backend::Backend<InvalidContext> && !jl::backend::Backend<InvalidHardware>);
static_assert(!jl::backend::Backend<InvalidParcel>);
static_assert(!jl::backend::Backend<MissingReader> && !jl::backend::Backend<MissingWriter>);
static_assert(jl::backend::Backend<PartlyInvalid> && jl::backend::ContextProvider<PartlyInvalid>);
static_assert(!jl::backend::HardwareBufferProvider<PartlyInvalid>);
static_assert(HasHardwareViews<CompleteProvider> && HasHardwareValues<CompleteProvider>);
static_assert(HasHardwareViews<HardwareOnly> && HasHardwareValues<HardwareOnly>);
static_assert(!HasHardwareViews<ContextOnly> && !HasHardwareValues<ContextOnly>);
static_assert(!HasHardwareViews<ParcelOnly> && !HasHardwareValues<ParcelOnly>);
static_assert(!HasHardwareViews<PartlyInvalid> && !HasHardwareValues<PartlyInvalid>);
static_assert(!HasHardwareViews<InvalidHardware> && !HasHardwareValues<InvalidHardware>);
static_assert(!HasHardwareViews<EmptyProvider> && !HasHardwareValues<EmptyProvider>);
static_assert(!HasHardwareViews<int> && !HasHardwareValues<int>);
static_assert(std::same_as<jl::graphics::HardwareBufferError<HardwareOnly>, DefaultError>);
static_assert(std::same_as<jl::DefaultBackend, contract_selection::Provider>);
static_assert(jl::backend::Backend<jl::DefaultBackend> && jl::backend::ContextProvider<jl::DefaultBackend>);
static_assert(!jl::backend::HardwareBufferProvider<jl::DefaultBackend>);
static_assert(std::same_as<jl::Result<int>, std::expected<int, jl::Error>>);
static_assert(jl::semantic::ErrorCode::invalid_argument() == jl::semantic::ErrorCode::invalid_argument());
static_assert(jl::semantic::HardwareBufferFormat::rgba8_unorm() == jl::semantic::HardwareBufferFormat::rgba8_unorm());

int checks = 0;
int failures = 0;
void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", description); }
}

void runtime_factories(unsigned input) noexcept {
    using Code = jl::semantic::ErrorCode;
    using Factory = Code (*)() noexcept;
    constexpr std::array<Factory, 5> factories{&Code::invalid_argument, &Code::invalid_state,
        &Code::not_supported, &Code::permission_denied, &Code::platform_error};
    constexpr std::array expected{Code::invalid_argument(), Code::invalid_state(),
        Code::not_supported(), Code::permission_denied(), Code::platform_error()};
    for (unsigned offset = 0; offset < factories.size(); ++offset) {
        const auto index = (input + offset) % factories.size();
        check(factories[index]() == expected[index], "constexpr factory is callable through a runtime-selected pointer");
    }
    const int before = RuntimeCode::factory_calls;
    const auto code = RuntimeCode::platform_error();
    AlternateError error{code, "runtime-created diagnostic", 91};
    check(RuntimeCode::factory_calls == before + 1 && error.code == code && error.native_code == 91,
          "non-constexpr backend factory is accepted and executes at runtime");
}

void actual_value_storage() noexcept {
    DefaultError error{jl::semantic::ErrorCode::permission_denied(), std::string(128, 'x'), 19};
    const auto* storage = error.message.data();
    auto moved = std::move(error);
    check(moved.code == jl::semantic::ErrorCode::permission_denied() && moved.native_code == 19,
          "exported error retains its actual code and native status");
    check(moved.message.data() == storage, "moving the payload preserves allocated diagnostic storage");
    jl::semantic::Capabilities capabilities{jl::semantic::Capability::software_window()};
    check(capabilities.supports(jl::semantic::Capability::software_window()) &&
          !capabilities.supports(jl::semantic::Capability::vulkan()), "capabilities preserve the exported named values");
    auto copied = capabilities;
    copied.set(jl::semantic::Capability::vulkan());
    check(!capabilities.supports(jl::semantic::Capability::vulkan()), "capability value copies do not alias");
    copied.set(jl::semantic::Capability::vulkan(), false);
    check(copied == capabilities, "capability removal restores the same value");
    using Flag = jl::semantic::HardwareBufferUsageFlag;
    const jl::semantic::HardwareBufferUsage read{Flag::cpu_read()};
    const auto usage = read | jl::semantic::HardwareBufferUsage{Flag::cpu_write()};
    check(usage.supports(Flag::cpu_read()) && usage.supports(Flag::cpu_write()) &&
          !usage.supports(Flag::gpu_sampled()), "usage combines real flag values");
    jl::semantic::HardwareBufferDescription<> description{3, 2, 1,
        jl::semantic::HardwareBufferFormat::rgba8_unorm(), usage, 5};
    check(description.width == 3 && description.height == 2 && description.stride_pixels == 5 &&
          description.usage.supports(Flag::cpu_write()), "description stores the selected actual format and usage types");
    DefaultParcelError failure{jl::semantic::ParcelErrorCode::out_of_bounds(), -22, 3, "bounded fixture"};
    const auto copied_failure = failure;
    check(copied_failure.code == failure.code && copied_failure.native_status == -22 &&
          copied_failure.position == 3 && copied_failure.detail == failure.detail &&
          copied_failure.message() == "bounded fixture", "Parcel error copies preserve code, cursor and static text");
    failure.detail = nullptr;
    check(failure.message().empty(), "Parcel error accepts an absent diagnostic without allocation");
}
} // namespace contract_test

int main(int argc, char**) noexcept {
    using namespace contract_test;
    runtime_factories(static_cast<unsigned>(argc));
    actual_value_storage();
    std::printf("Backend contracts: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
