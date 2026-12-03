#include <backend/contracts/backend.hpp>
#include <sdk/view/surface_control.hpp>

#include <array>
#include <cstdio>
#include <limits>
#include <type_traits>
#include <variant>

namespace {

using Hardware = hardware_fixture::HardwareBuffer;
using Native = surface_fixture::Native;
using Surface = sdk::view::SurfaceControl<>;
struct ApplicationError { int identity; };
using ApplicationResult = std::expected<void, ApplicationError>;

struct GoodCallback { ApplicationResult operator()(sdk::graphics::RgbaFrame) noexcept; };
struct ThrowingCallback { ApplicationResult operator()(sdk::graphics::RgbaFrame); };
struct VoidCallback { void operator()(sdk::graphics::RgbaFrame) noexcept; };
struct BoolCallback { std::expected<bool, ApplicationError> operator()(sdk::graphics::RgbaFrame) noexcept; };
struct ThrowingError { ThrowingError(ThrowingError&&); };
struct ThrowingErrorCallback { std::expected<void, ThrowingError> operator()(sdk::graphics::RgbaFrame) noexcept; };

struct OtherHardware : Hardware {
    class Buffer {
    public:
        void release() noexcept;
        bool valid() const noexcept;
        static std::expected<core::owned<Buffer>, Status> allocate(
            std::uint32_t, std::uint32_t, std::uint32_t, Format, Usage) noexcept;
        std::expected<Description, Status> description() const noexcept;
        std::expected<core::owned<Mapping>, Status> lock(CpuAccess, CpuAccess, std::optional<Fence>) const noexcept;
    };
};
struct WrongComposition {
    using HardwareBuffer = OtherHardware;
    using SurfaceControl = Native;
};
struct ThrowingSurface {
    using Status = Native::Status;
    using Error = Native::Error;
    using Visibility = Native::Visibility;
    using Transparency = Native::Transparency;
    void release() noexcept;
    bool valid() const noexcept;
    std::expected<void, Error> present(Hardware::Buffer, core::owned<Hardware::Fence>,
        core::semantic::Extent, std::int32_t, Visibility, Transparency) const;
};

static_assert(backend::contracts::Backend<surface_fixture::Provider>);
static_assert(backend::contracts::hardware::HardwareBuffer::Component<OtherHardware>);
static_assert(!backend::contracts::view::SurfaceControl::Provider<WrongComposition>);
static_assert(!backend::contracts::view::SurfaceControl::Component<ThrowingSurface, Hardware>);
static_assert(core::Reference<Surface> && sizeof(Surface) == sizeof(Native));
static_assert(backend::contracts::view::SurfaceControl::Callback<GoodCallback, sdk::graphics::RgbaFrame>);
static_assert(!backend::contracts::view::SurfaceControl::Callback<ThrowingCallback, sdk::graphics::RgbaFrame>);
static_assert(!backend::contracts::view::SurfaceControl::Callback<VoidCallback, sdk::graphics::RgbaFrame>);
static_assert(!backend::contracts::view::SurfaceControl::Callback<BoolCallback, sdk::graphics::RgbaFrame>);
static_assert(!backend::contracts::view::SurfaceControl::Callback<ThrowingErrorCallback, sdk::graphics::RgbaFrame>);

int checks = 0;
int failures = 0;
void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", description); }
}

void reset() noexcept {
    check(Hardware::counts.live_storage == 0, "prior draw released every buffer reference");
    Hardware::counts = {};
}

void frame_bounds() noexcept {
    std::array<std::byte, 28> pixels{};
    using sdk::graphics::RgbaFrame;
    check(RgbaFrame{pixels, {3, 2}, 16}.valid(), "minimal final-row storage is valid");
    check(!RgbaFrame{std::span(pixels).first(27), {3, 2}, 16}.valid(), "one byte of missing final-row storage fails");
    check(!RgbaFrame{pixels, {3, 2}, 11}.valid(), "short row stride fails");
    check(!RgbaFrame{pixels, {0, 2}, 16}.valid() && !RgbaFrame{pixels, {3, -1}, 16}.valid(), "nonpositive extent fails");
    check(!RgbaFrame{pixels, {1, 3}, std::numeric_limits<std::size_t>::max()}.valid(), "row offset overflow fails");
    check(RgbaFrame{std::span(pixels).first(4), {1, 1}, std::numeric_limits<std::size_t>::max()}.valid(),
          "single row does not require unused trailing stride storage");
    check(!RgbaFrame{}.valid(), "empty frame is invalid");
}

void validation_and_success() noexcept {
    reset();
    Native::State state;
    const Surface surface{Native{state}};
    int callbacks = 0;
    const auto callback = [&](sdk::graphics::RgbaFrame frame) noexcept -> ApplicationResult {
        ++callbacks;
        check(frame.valid() && frame.extent == core::semantic::Extent{3, 2} && frame.stride_bytes == 12,
              "callback receives the selected mapping with checked RGBA layout");
        check(Hardware::counts.locks == 1 && Hardware::counts.unmaps == 0 && state.submissions == 0,
              "callback runs while mapped and before unlock/presentation");
        frame.pixels[0] = std::byte{23};
        return {};
    };
    const auto empty = Surface{}.draw_rgba({3, 2}, callback);
    check(!empty && empty.error().index() == 0 &&
              std::get<0>(empty.error()).code == Native::Status::invalid_state(), "empty surface uses selected status");
    for (const auto extent : {core::semantic::Extent{0, 1}, {1, -1}, {4097, 1}, {1, 4097}}) {
        const auto rejected = surface.draw_rgba(extent, callback);
        check(!rejected && rejected.error().index() == 0 &&
                  std::get<0>(rejected.error()).code == Native::Status::invalid_argument(), "draw policy rejects invalid/oversized extent");
    }
    check(Hardware::counts.allocations == 0 && callbacks == 0, "frontend validation precedes allocation and callbacks");
    const auto result = surface.draw_rgba({3, 2}, callback);
    static_assert(std::same_as<typename decltype(result)::error_type,
        std::variant<Native::Error, Hardware::Status, ApplicationError>>);
    check(result && callbacks == 1 && state.submissions == 1, "one valid draw submits once");
    check(state.observed_unlocked && state.observed_fence && state.observed_usage,
          "presentation receives an unlocked buffer, owned fence, and frontend default usage");
    check(state.extent == core::semantic::Extent{3, 2} && state.z_order == 1 &&
              state.visibility == Native::Visibility::visible() && state.transparency == Native::Transparency::opaque(),
          "frontend chooses geometry and presentation policy through exact selected code types");
    check(Hardware::counts.unmaps == 1 && Hardware::counts.closed_fences == 1 && Hardware::counts.live_storage == 0,
          "successful submission releases local mapping, fence obligation, and buffer");
    check(state.releases == 0, "borrowed surface never releases its external owner");
}

void native_failures() noexcept {
    const auto callback = [](sdk::graphics::RgbaFrame) noexcept -> ApplicationResult { return {}; };
    reset();
    Native::State allocation_state;
    Hardware::counts.allocation_failure = Hardware::Status::fixture_failure();
    const auto allocation = Surface{Native{allocation_state}}.draw_rgba({2, 2}, callback);
    check(!allocation && allocation.error().index() == 1 &&
              std::get<1>(allocation.error()) == Hardware::Status::fixture_failure() && Hardware::counts.locks == 0,
          "allocation error retains the independent hardware status identity and native value");
    reset();
    Native::State description_state;
    Hardware::counts.description_failure = Hardware::Status::fixture_failure();
    const auto description = Surface{Native{description_state}}.draw_rgba({2, 2}, callback);
    check(!description && description.error().index() == 1 && Hardware::counts.live_storage == 0 && Hardware::counts.locks == 0,
          "description failure releases allocation before any mapping");
    reset();
    Native::State mapping_state;
    Hardware::counts.mapping_failure = Hardware::Status::fixture_failure();
    const auto mapping = Surface{Native{mapping_state}}.draw_rgba({2, 2}, callback);
    check(!mapping && mapping.error().index() == 1 && mapping_state.submissions == 0 && Hardware::counts.live_storage == 0,
          "mapping error is returned without callback or submission");
    reset();
    Native::State address_state;
    Hardware::counts.null_mapping = true;
    const auto address = Surface{Native{address_state}}.draw_rgba({2, 2}, callback);
    check(!address && address.error().index() == 1 &&
              std::get<1>(address.error()) == Hardware::Status::bad_address() &&
              Hardware::counts.unmaps == 1 && Hardware::counts.closed_fences == 1 && Hardware::counts.live_storage == 0,
          "invalid mapped address explicitly unlocks and releases the resulting fence");
    reset();
    Native::State presentation_state;
    presentation_state.failure = Native::Error{Native::Status::submission_failed(), 71, "target-specific failure"};
    const auto presentation = Surface{Native{presentation_state}}.draw_rgba({2, 2}, callback);
    check(!presentation && presentation.error().index() == 0 &&
              std::get<0>(presentation.error()).native_status == 71 &&
              std::get<0>(presentation.error()).detail == "target-specific failure" &&
              Hardware::counts.live_storage == 0 && Hardware::counts.closed_fences == 1,
          "presentation error preserves exact target payload and consumes fence on failure");
}

void callback_failure_and_unlock() noexcept {
    reset();
    Native::State state;
    const auto callback = [](sdk::graphics::RgbaFrame) noexcept -> ApplicationResult {
        return std::unexpected(ApplicationError{101});
    };
    const auto failed = Surface{Native{state}}.draw_rgba({2, 2}, callback);
    check(!failed && failed.error().index() == 2 && std::get<2>(failed.error()).identity == 101,
          "callback error retains its exact type and value");
    check(state.submissions == 0 && Hardware::counts.unmaps == 1 && Hardware::counts.closed_fences == 1 &&
              Hardware::counts.live_storage == 0, "failed callback unlocks once and never submits");
    reset();
    Hardware::counts.unlock_failure = Hardware::Status::fixture_failure();
    const auto both = Surface{Native{state}}.draw_rgba({2, 2}, callback);
    check(!both && both.error().index() == 1 && std::get<1>(both.error()) == Hardware::Status::fixture_failure() &&
              state.submissions == 0 && Hardware::counts.unmaps == 1 && Hardware::counts.live_storage == 0,
          "ordinary unlock failure takes precedence and consumes mapping without a second cleanup");
    reset();
    const auto duplicate = Surface{Native{state}}.draw_rgba({2, 2}, [](sdk::graphics::RgbaFrame) noexcept -> std::expected<void, Native::Error> {
        return std::unexpected(Native::Error{Native::Status::submission_failed(), 107, "application domain"});
    });
    static_assert(std::same_as<typename decltype(duplicate)::error_type,
        std::variant<Native::Error, Hardware::Status, Native::Error>>);
    check(!duplicate && duplicate.error().index() == 2 && std::get<2>(duplicate.error()).native_status == 107,
          "equal native/callback error types remain distinguishable by explicit variant index");
}

void layout_validation() noexcept {
    reset();
    Hardware::Usage usage;
    usage.set_cpu_write(Hardware::CpuAccess::often());
    const std::array wrong{
        Hardware::Description{3, 2, 1, Hardware::Format::rgba8_unorm(), usage, 3},
        Hardware::Description{2, 2, 2, Hardware::Format::rgba8_unorm(), usage, 2},
        Hardware::Description{2, 2, 1, Hardware::Format::opaque(), usage, 2},
        Hardware::Description{2, 2, 1, Hardware::Format::rgba8_unorm(), usage, 1},
        Hardware::Description{2, 2, 1, Hardware::Format::rgba8_unorm(), Hardware::Usage{}, 2},
    };
    for (const auto& description : wrong) {
        Hardware::counts.description_override = description;
        Native::State state;
        int callbacks = 0;
        const auto result = Surface{Native{state}}.draw_rgba({2, 2}, [&](sdk::graphics::RgbaFrame) noexcept -> ApplicationResult {
            ++callbacks;
            return {};
        });
        check(!result && callbacks == 0 && Hardware::counts.locks == 0 && state.submissions == 0 &&
                  Hardware::counts.live_storage == 0, "incompatible native layout fails before mapping/callback");
    }
}

} // namespace

int main() noexcept {
    frame_bounds();
    validation_and_success();
    native_failures();
    callback_failure_and_unlock();
    layout_validation();
    std::printf("sdk_surface_control_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
