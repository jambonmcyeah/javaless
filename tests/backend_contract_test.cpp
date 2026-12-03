#include <backend/contracts/backend.hpp>
#include <backend/selected.hpp>
#include <core/result.hpp>
#include <sdk/hardware/hardware_buffer.hpp>

#include <array>
#include <cstdio>
#include <string>
#include <type_traits>
#include <utility>

namespace contract_test {

using DefaultError = core::semantic::Error<>;
using DefaultParcelError = core::semantic::ParcelError;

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
using AlternateError = core::semantic::Error<RuntimeCode>;

// The stored code is authoritative. A payload need not repeat its type in a
// public alias, and a misleading alias cannot make an invalid field conform.
struct UnaliasedError {
    RuntimeCode code;
    std::string message;
    int native_code = 0;
};
struct MismatchedError {
    using Code = RuntimeCode;
    int code = 0;
    std::string message;
    int native_code = 0;
};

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
    using Extent = core::semantic::Extent;
    void release() noexcept;
    Extent extent() const noexcept;
    std::expected<void, Error> redraw() const noexcept;
};
template<class ErrorValue = DefaultError, class WindowType = WindowView<ErrorValue>>
struct ContextView {
    using Error = ErrorValue;
    using Window = WindowType;
    using Capabilities = core::semantic::Capabilities;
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
    std::expected<core::owned<Fence>, Error> unlock() noexcept;
};
template<class ErrorValue = DefaultError, class MappingType = MappingView<ErrorValue>,
         class DescriptionType = core::semantic::HardwareBufferDescription<>>
struct BufferView {
    using Error = ErrorValue;
    using Description = DescriptionType;
    using Usage = typename Description::Usage;
    using Mapping = MappingType;
    using Fence = typename Mapping::Fence;
    void release() noexcept;
    static std::expected<core::owned<BufferView>, Error> allocate(const Description&) noexcept;
    std::expected<Description, Error> describe() const noexcept;
    std::expected<core::owned<Mapping>, Error> lock_rgba8888(Usage, std::optional<Fence>) const noexcept;
};
struct BorrowedAllocation : BufferView<> {
    static std::expected<BorrowedAllocation, Error> allocate(const Description&) noexcept;
};
struct WrongDescriptionFields : core::semantic::HardwareBufferDescription<> { std::int64_t width = 0; };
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
    static Result<core::owned<ParcelView>> create() noexcept;
    static Result<core::owned<ParcelView>> from_bytes(std::span<const std::uint8_t>) noexcept;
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
    typename sdk::hardware::HardwareBuffer<Provider>;
    typename sdk::hardware::RgbaMapping<Provider>;
    typename sdk::hardware::SyncFence<Provider>;
};

template<class Provider>
concept HasHardwareValues = requires {
    typename sdk::hardware::HardwareBufferError<Provider>;
    typename sdk::hardware::HardwareBufferErrorCode<Provider>;
    typename sdk::hardware::HardwareBufferDescription<Provider>;
    typename sdk::hardware::HardwareBufferFormat<Provider>;
    typename sdk::hardware::HardwareBufferUsage<Provider>;
    typename sdk::hardware::HardwareBufferUsageFlag<Provider>;
};

static_assert(backend::contracts::ClosedCode<core::semantic::ErrorCode>);
static_assert(backend::contracts::ErrorCode<core::semantic::ErrorCode>);
static_assert(backend::contracts::ErrorCode<RuntimeCode>);
static_assert(backend::contracts::Error<DefaultError> && backend::contracts::Error<AlternateError>);
static_assert(backend::contracts::Error<UnaliasedError>);
static_assert(!backend::contracts::Error<MismatchedError>);
static_assert(!backend::contracts::ClosedCode<RawCode> && !backend::contracts::ClosedCode<int>);
static_assert(!backend::contracts::ClosedCode<DefaultCode>);
static_assert(!backend::contracts::ClosedCode<IntegerConstructibleCode>);
static_assert(!backend::contracts::ClosedCode<IntegerCastCode>);
static_assert(!backend::contracts::ClosedCode<ThrowingEquality>);
static_assert(backend::contracts::ClosedCode<FactoryFixture<true, false>>);
static_assert(backend::contracts::ClosedCode<FactoryFixture<false, true>>);
static_assert(!backend::contracts::ErrorCode<FactoryFixture<true, false>>);
static_assert(!backend::contracts::ErrorCode<FactoryFixture<false, true>>);
static_assert(backend::contracts::os::Capability<core::semantic::Capability>);
static_assert(backend::contracts::os::Capabilities<core::semantic::Capabilities>);
static_assert(backend::contracts::hardware::HardwareBufferFormat<core::semantic::HardwareBufferFormat>);
static_assert(backend::contracts::hardware::HardwareBufferUsageFlag<core::semantic::HardwareBufferUsageFlag>);
static_assert(!backend::contracts::hardware::HardwareBufferFormat<BadFormat>);
static_assert(!backend::contracts::hardware::HardwareBufferUsageFlag<ThrowingFlag>);
static_assert(backend::contracts::os::ParcelErrorCode<core::semantic::ParcelErrorCode>);
static_assert(backend::contracts::os::ParcelError<DefaultParcelError>);
static_assert(!backend::contracts::os::ParcelError<DefaultError>);
static_assert(backend::contracts::view::Window<WindowView<>> && backend::contracts::content::Context<ContextView<>>);
static_assert(backend::contracts::content::Context<ContextView<AlternateError>>);
static_assert(backend::contracts::content::Context<ContextView<UnaliasedError>>);
static_assert(!backend::contracts::content::Context<MissingFinish>);
static_assert(!backend::contracts::view::Window<WrongResult> && !backend::contracts::view::Window<ThrowingOperation>);
static_assert(!backend::contracts::view::Window<WrongError> && !backend::contracts::view::Window<MutableOnlyOperation>);
static_assert(!backend::contracts::view::Window<MissingRelease>);
static_assert(!backend::contracts::content::Context<ContextView<DefaultError, WindowView<AlternateError>>>);
static_assert(backend::contracts::hardware::HardwareBuffer<BufferView<>>);
static_assert(backend::contracts::hardware::HardwareBuffer<BufferView<AlternateError>>);
static_assert(!backend::contracts::hardware::HardwareBuffer<BorrowedAllocation>);
static_assert(!backend::contracts::hardware::HardwareBuffer<WrongUsageAssociation>);
static_assert(!backend::contracts::hardware::HardwareBuffer<BufferView<DefaultError, MappingView<AlternateError>>>);
static_assert(!backend::contracts::hardware::HardwareBufferDescription<WrongDescriptionFields>);
static_assert(backend::contracts::os::Parcel<ParcelView<>>);
static_assert(!backend::contracts::os::Parcel<ParcelView<DefaultError>>);
static_assert(backend::contracts::Backend<CompleteProvider>);
static_assert(backend::contracts::Backend<ContextOnly> && backend::contracts::content::ContextProvider<ContextOnly>);
static_assert(backend::contracts::Backend<HardwareOnly> && backend::contracts::hardware::HardwareBufferProvider<HardwareOnly>);
static_assert(backend::contracts::Backend<ParcelOnly> && backend::contracts::os::ParcelProvider<ParcelOnly>);
static_assert(!backend::contracts::content::ContextProvider<HardwareOnly>);
static_assert(!backend::contracts::hardware::HardwareBufferProvider<ParcelOnly>);
static_assert(!backend::contracts::os::ParcelProvider<ContextOnly>);
static_assert(!backend::contracts::Backend<EmptyProvider>);
static_assert(!backend::contracts::Backend<int> && !backend::contracts::Backend<void>);
static_assert(!backend::contracts::Backend<InvalidContext> && !backend::contracts::Backend<InvalidHardware>);
static_assert(!backend::contracts::Backend<InvalidParcel>);
static_assert(!backend::contracts::Backend<MissingReader> && !backend::contracts::Backend<MissingWriter>);
static_assert(backend::contracts::Backend<PartlyInvalid> && backend::contracts::content::ContextProvider<PartlyInvalid>);
static_assert(!backend::contracts::hardware::HardwareBufferProvider<PartlyInvalid>);
static_assert(HasHardwareViews<CompleteProvider> && HasHardwareValues<CompleteProvider>);
static_assert(HasHardwareViews<HardwareOnly> && HasHardwareValues<HardwareOnly>);
static_assert(!HasHardwareViews<ContextOnly> && !HasHardwareValues<ContextOnly>);
static_assert(!HasHardwareViews<ParcelOnly> && !HasHardwareValues<ParcelOnly>);
static_assert(!HasHardwareViews<PartlyInvalid> && !HasHardwareValues<PartlyInvalid>);
static_assert(!HasHardwareViews<InvalidHardware> && !HasHardwareValues<InvalidHardware>);
static_assert(!HasHardwareViews<EmptyProvider> && !HasHardwareValues<EmptyProvider>);
static_assert(!HasHardwareViews<int> && !HasHardwareValues<int>);
static_assert(std::same_as<sdk::hardware::HardwareBufferError<HardwareOnly>, DefaultError>);
static_assert(std::same_as<backend::DefaultBackend, contract_selection::Provider>);
static_assert(backend::contracts::Backend<backend::DefaultBackend> && backend::contracts::content::ContextProvider<backend::DefaultBackend>);
static_assert(!backend::contracts::hardware::HardwareBufferProvider<backend::DefaultBackend>);
static_assert(std::same_as<core::Result<int>, std::expected<int, core::Error>>);
static_assert(core::semantic::ErrorCode::invalid_argument() == core::semantic::ErrorCode::invalid_argument());
static_assert(core::semantic::HardwareBufferFormat::rgba8_unorm() == core::semantic::HardwareBufferFormat::rgba8_unorm());
static_assert([]() noexcept {
    core::semantic::Extent extent;
    return extent.width == 0 && extent.height == 0;
}());

int checks = 0;
int failures = 0;
void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", description); }
}

void runtime_factories(unsigned input) noexcept {
    using Code = core::semantic::ErrorCode;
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
    core::semantic::Extent empty_extent;
    check(empty_extent.width == 0 && empty_extent.height == 0,
          "default-initialized extents describe an empty view");
    DefaultError error{core::semantic::ErrorCode::permission_denied(), std::string(128, 'x'), 19};
    const auto* storage = error.message.data();
    auto moved = std::move(error);
    check(moved.code == core::semantic::ErrorCode::permission_denied() && moved.native_code == 19,
          "exported error retains its actual code and native status");
    check(moved.message.data() == storage, "moving the payload preserves allocated diagnostic storage");
    core::semantic::Capabilities capabilities{core::semantic::Capability::software_window()};
    check(capabilities.supports(core::semantic::Capability::software_window()) &&
          !capabilities.supports(core::semantic::Capability::vulkan()), "capabilities preserve the exported named values");
    auto copied = capabilities;
    copied.set(core::semantic::Capability::vulkan());
    check(!capabilities.supports(core::semantic::Capability::vulkan()), "capability value copies do not alias");
    copied.set(core::semantic::Capability::vulkan(), false);
    check(copied == capabilities, "capability removal restores the same value");
    using Flag = core::semantic::HardwareBufferUsageFlag;
    const core::semantic::HardwareBufferUsage read{Flag::cpu_read()};
    const auto usage = read | core::semantic::HardwareBufferUsage{Flag::cpu_write()};
    check(usage.supports(Flag::cpu_read()) && usage.supports(Flag::cpu_write()) &&
          !usage.supports(Flag::gpu_sampled()), "usage combines real flag values");
    core::semantic::HardwareBufferDescription<> description{3, 2, 1,
        core::semantic::HardwareBufferFormat::rgba8_unorm(), usage, 5};
    check(description.width == 3 && description.height == 2 && description.stride_pixels == 5 &&
          description.usage.supports(Flag::cpu_write()), "description stores the selected actual format and usage types");
    DefaultParcelError failure{core::semantic::ParcelErrorCode::out_of_bounds(), -22, 3, "bounded fixture"};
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
