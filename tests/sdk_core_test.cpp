#include <javaless/app/activity_session.hpp>
#include <javaless/graphics/extent.hpp>
#include <javaless/integration/context.hpp>
#include "tests/backends/fake/backend.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace semantic_test { struct SwappedErrorDomain {}; }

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
        // Equal ordinal sets, deliberately reversed semantic order.
        enum class Value {
            invalid_state, invalid_argument, not_supported, permission_denied, platform_error, count,
        };
        explicit constexpr Code(Value value) noexcept : value_(value) {}
        Value value_;
    };
};
}

namespace {

using namespace jl;

int checks = 0;
int failures = 0;

void check(bool condition, std::string_view description) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

using TestContext = content::Context<>;

struct MissingFinish : testing::fake::Provider {
    using WrongSignature = void() noexcept;
    [[maybe_unused]] inline static WrongSignature* finish = nullptr;
};
struct WrongResult : testing::fake::Provider {
    using WrongSignature = bool(ref<State>) noexcept;
    [[maybe_unused]] inline static WrongSignature* redraw = nullptr;
};
struct ThrowingOperation : testing::fake::Provider {
    // A type-only negative fixture; no project throwing function is implemented.
    using ThrowingSignature = Status(ref<State>);
    [[maybe_unused]] inline static ThrowingSignature* redraw = nullptr;
};
struct FrontendDomainBackend : testing::fake::Provider {
    using Domain = semantic::FrontendDomain<testing::fake::Provider>;
};
struct OtherProvider : testing::fake::Provider {};

// Aggregate validation must not instantiate a Context for an explicitly
// unavailable State, and must validate every provided component completely.
struct UnsupportedComponents {
    using State = void;
    using HardwareBuffer = void;
    using Parcel = void;
};
struct MissingComponents { using State = void; };
struct BadState : UnsupportedComponents { using State = int; };
struct BadHardwareBuffer : UnsupportedComponents { using HardwareBuffer = int; };
struct BadParcel : UnsupportedComponents { using Parcel = int; };
struct ParcelWithoutAdapters final {
    using Domain = testing::fake::Domain;
    using Reader = void;
    using Writer = void;
    ParcelWithoutAdapters() noexcept = default;
    ~ParcelWithoutAdapters() noexcept = default;
    ParcelWithoutAdapters(const ParcelWithoutAdapters&) = delete;
    ParcelWithoutAdapters& operator=(const ParcelWithoutAdapters&) = delete;
    ParcelWithoutAdapters(ParcelWithoutAdapters&&) noexcept = default;
    ParcelWithoutAdapters& operator=(ParcelWithoutAdapters&&) noexcept = default;
    // Type-only declarations: these fixtures never implement a fake transport.
    static std::expected<ParcelWithoutAdapters, semantic::ParcelError<Domain>> create() noexcept;
    static std::expected<ParcelWithoutAdapters, semantic::ParcelError<Domain>> from_bytes(
        std::span<const std::uint8_t>) noexcept;
};
struct IncompleteParcelProvider : UnsupportedComponents { using Parcel = ParcelWithoutAdapters; };

template<class T>
concept HasFrontendContext = requires { typename content::Context<T>; };
template<class T>
concept HasFrontendWindow = requires { typename view::Window<T>; };

static_assert(backend::Backend<testing::fake::Provider>);
static_assert(backend::Backend<UnsupportedComponents>);
static_assert(!backend::Backend<MissingComponents>);
static_assert(!backend::Backend<BadState>);
static_assert(!backend::Backend<BadHardwareBuffer>);
static_assert(!backend::Backend<BadParcel>);
static_assert(backend::Parcel<ParcelWithoutAdapters>);
static_assert(!backend::ParcelProvider<IncompleteParcelProvider>);
static_assert(!backend::Backend<IncompleteParcelProvider>);
static_assert(!HasFrontendContext<UnsupportedComponents>);
static_assert(!HasFrontendWindow<UnsupportedComponents>);

static_assert(backend::Context<testing::fake::Provider>);
static_assert(!backend::Context<MissingFinish>);
static_assert(!backend::Window<WrongResult>);
static_assert(!backend::Window<ThrowingOperation>);
static_assert(!backend::Context<FrontendDomainBackend>);
static_assert(!backend::Context<int>);
static_assert(!semantic::error_codes_correspond<semantic_test::SwappedErrorDomain,
                                               semantic::FrontendDomain<DefaultBackend>>());
static_assert(semantic::error_codes_correspond<testing::fake::Domain,
                                              semantic::FrontendDomain<DefaultBackend>>());
static_assert(semantic::capabilities_correspond<testing::fake::Domain,
                                               semantic::FrontendDomain<DefaultBackend>>());
static_assert(!std::same_as<Error<>, testing::fake::Provider::Error>);
static_assert(!std::same_as<ErrorCode<>, testing::fake::Provider::ErrorCode>);
template<class T>
concept IntegerCastable = requires(T code) { static_cast<int>(code); };
static_assert(!std::is_enum_v<ErrorCode<>>);
static_assert(!std::is_default_constructible_v<ErrorCode<>>);
static_assert(!std::is_constructible_v<ErrorCode<>, int>);
static_assert(!IntegerCastable<ErrorCode<>>);
static_assert(!std::is_enum_v<os::Capability<>>);
static_assert(!std::is_default_constructible_v<os::Capability<>>);
static_assert(!std::is_constructible_v<os::Capability<>, int>);
static_assert(!IntegerCastable<os::Capability<>>);
static_assert(std::is_trivially_copyable_v<ErrorCode<>>);
static_assert(std::is_trivially_copyable_v<os::Capability<>>);
static_assert(ErrorCode<>::invalid_state() == ErrorCode<>::invalid_state());
static_assert(ErrorCode<>::invalid_state() != ErrorCode<>::platform_error());
static_assert(os::Capability<>::vulkan() != os::Capability<>::software_window());
static_assert(semantic::map_error_code<semantic::FrontendDomain<DefaultBackend>, testing::fake::Domain>(
                  testing::fake::Provider::ErrorCode::platform_error()) == ErrorCode<>::platform_error());
static_assert(!std::same_as<graphics::Extent<>, testing::fake::Provider::Extent>);
static_assert(!std::same_as<os::Capabilities<>, testing::fake::Provider::Capabilities>);
static_assert(!std::same_as<Error<>, Error<OtherProvider>>);
static_assert(!std::same_as<graphics::Extent<>, graphics::Extent<OtherProvider>>);
static_assert(!std::same_as<app::Activity<>, app::Activity<OtherProvider>>);
static_assert(sizeof(content::Context<>) == sizeof(void*));
static_assert(sizeof(view::Window<>) == sizeof(void*));
static_assert(!std::is_polymorphic_v<content::Context<>>);
static_assert(!std::is_polymorphic_v<view::Window<>>);
static_assert(std::is_polymorphic_v<app::Activity<>>);
static_assert(!std::is_copy_assignable_v<content::Context<>>);
static_assert(!std::is_move_assignable_v<content::Context<>>);
static_assert(!std::is_copy_assignable_v<view::Window<>>);
static_assert(!std::is_move_assignable_v<view::Window<>>);
static_assert(!std::is_constructible_v<content::Context<>, ref<testing::fake::State>>);
static_assert(!std::is_constructible_v<view::Window<>, ref<testing::fake::State>>);
static_assert(std::same_as<decltype(view::FocusEvent{true}), view::FocusEvent<>>);

void static_backend_tests() noexcept {
    testing::fake::State state;
    auto context = integration::ContextAccess::create(state);
    auto copied_context = context;
    check(context.window()->extent() == graphics::Extent<>{3,2} &&
          context.package_name() == "test.sdk", "static provider values map into frontend domains");
    state.extent = {8, 6};
    check(copied_context.window()->extent() == graphics::Extent<>{8,6},
          "copied facade preserves its original borrowed state");
    check(context.window()->redraw().has_value() && context.finish().has_value() &&
          state.redraw_calls == 1 && state.finish_calls == 1,
          "frontend invokes the selected backend operations directly");
    using BackendCode = testing::fake::Provider::ErrorCode;
    constexpr std::array pairs{
        std::pair{BackendCode::invalid_argument(), ErrorCode<>::invalid_argument()},
        std::pair{BackendCode::invalid_state(), ErrorCode<>::invalid_state()},
        std::pair{BackendCode::not_supported(), ErrorCode<>::not_supported()},
        std::pair{BackendCode::permission_denied(), ErrorCode<>::permission_denied()},
        std::pair{BackendCode::platform_error(), ErrorCode<>::platform_error()},
    };
    for (const auto& [backend_code, frontend_code] : pairs) {
        state.redraw_error.emplace(testing::fake::Provider::Error{
            backend_code, "a backend diagnostic retained across the typed boundary", 73});
        const auto failed = context.window()->redraw();
        check(!failed && failed.error().code == frontend_code &&
              failed.error().message == "a backend diagnostic retained across the typed boundary" &&
              failed.error().native_code == 73,
              "each named backend error maps without losing diagnostics");
    }
    auto caps = context.capabilities();
    caps.set(os::Capability<>::vulkan());
    check(caps.supports(os::Capability<>::vulkan()) &&
          !context.capabilities().supports(os::Capability<>::vulkan()),
          "frontend capability values never alias backend-domain storage");
    state.capabilities.set(testing::fake::Provider::Capability::software_window());
    check(context.capabilities().supports(os::Capability<>::software_window()),
          "backend capability updates cross the typed boundary");
    auto explicit_context = integration::ContextAccess::create<OtherProvider>(state);
    static_assert(std::same_as<decltype(explicit_context.finish()), Status<OtherProvider>>);
    check(explicit_context.finish().has_value(),
          "explicit provider selection keeps its own frontend result domain");
    app::Activity<OtherProvider> other_activity;
    app::ActivitySession<OtherProvider> other_session(other_activity, explicit_context);
    check(other_session.create().has_value() && other_session.resume().has_value(),
          "explicit provider activity and session compose without selected-type erasure");
}


class RecordingActivity final : public app::Activity<> {
public:
    std::vector<std::string> calls;
    std::optional<std::string> fail_next;
    std::function<void()> on_start_hook;
    std::optional<ref<content::Context<>>> received_context;
    // Record the address for forwarding checks; never dereference it after the callback.
    std::byte* drawn_data = nullptr;
    std::size_t drawn_size = 0;
    graphics::Extent<> drawn_extent{};
    std::size_t drawn_stride = 0;

    [[nodiscard]] Status<> on_create(ref<content::Context<>> context) noexcept override {
        received_context.emplace(context);
        return record("create");
    }
    [[nodiscard]] Status<> on_start() noexcept override {
        if (on_start_hook) { on_start_hook(); }
        return record("start");
    }
    [[nodiscard]] Status<> on_resume() noexcept override { return record("resume"); }
    [[nodiscard]] Status<> on_pause() noexcept override { return record("pause"); }
    [[nodiscard]] Status<> on_stop() noexcept override { return record("stop"); }
    [[nodiscard]] Status<> on_destroy() noexcept override { return record("destroy"); }
    [[nodiscard]] Status<> on_draw(std::span<std::byte> pixels, graphics::Extent<> extent,
                                    std::size_t stride_bytes) noexcept override {
        drawn_data = pixels.data();
        drawn_size = pixels.size();
        drawn_extent = extent;
        drawn_stride = stride_bytes;
        if (!pixels.empty()) pixels.front() = std::byte{0x5a};
        return record("draw");
    }
    [[nodiscard]] Result<bool, Error<>> on_input(ref<const view::InputEvent<>>) noexcept override {
        calls.emplace_back("input");
        return true;
    }
    [[nodiscard]] Result<bool, Error<>> on_back() noexcept override {
        calls.emplace_back("back");
        return true;
    }

private:
    [[nodiscard]] Status<> record(std::string_view name) noexcept {
        calls.emplace_back(name);
        if (fail_next == name) {
            fail_next.reset();
            return std::unexpected(Error<>{ErrorCode<>::platform_error(), std::string(name), 73});
        }
        return {};
    }
};

void lifecycle_tests() noexcept {
    static_assert(!std::is_copy_constructible_v<app::ActivitySession<>>);
    static_assert(!std::is_move_constructible_v<app::ActivitySession<>>);
    static_assert(std::is_same_v<decltype(std::declval<content::Context<>&>().window()), ref<view::Window<>>>);
    static_assert(std::is_same_v<decltype(std::declval<const content::Context<>&>().capabilities()),
                                 os::Capabilities<>>);
    static_assert(std::is_constructible_v<app::ActivitySession<>, RecordingActivity&, TestContext&>);
    static_assert(!std::is_constructible_v<app::ActivitySession<>, RecordingActivity&&, TestContext&>);
    static_assert(std::is_invocable_v<decltype(&app::ActivitySession<>::input),
                                     app::ActivitySession<>&, const view::InputEvent<>&>);
    static_assert(!std::is_invocable_v<decltype(&app::ActivitySession<>::input),
                                      app::ActivitySession<>&, view::InputEvent<>&&>);
    static_assert(noexcept(std::declval<app::ActivitySession<>&>().create()));
    static_assert(noexcept(std::declval<app::ActivitySession<>&>().draw(
        std::declval<std::span<std::byte>>(), std::declval<graphics::Extent<>>(), std::size_t{})));
    RecordingActivity activity;
    testing::fake::State state;
    auto context = integration::ContextAccess::create(state);
    app::ActivitySession<> session(activity, context);
    std::array<std::byte, 28> pixels{};
    const graphics::Extent<> extent{3, 2};
    constexpr std::size_t stride_bytes = 16;
    const view::InputEvent<> input = view::FocusEvent<>{true};

    check(!session.resume() && !session.stop() && !session.draw(pixels, extent, stride_bytes) && !session.destroy(),
          "a new session cannot dispatch work before creation");
    check(activity.calls.empty(), "invalid transitions do not call the application");
    check(session.create().has_value() && activity.received_context && std::addressof(**activity.received_context) == &context,
          "creation delivers the session's borrowed context");
    check(!session.create(), "creation cannot be repeated");
    check(session.draw(pixels, extent, stride_bytes).has_value(), "a created visible activity can draw before resume");
    check(activity.drawn_data == pixels.data() && activity.drawn_size == pixels.size() &&
              activity.drawn_extent == extent && activity.drawn_stride == stride_bytes,
          "draw forwards the caller's borrowed bytes, extent and stride unchanged");
    check(pixels.front() == std::byte{0x5a}, "draw gives the application access to the original writable bytes");
    check(session.resume().has_value(), "first resume starts and resumes the activity");
    check(session.resume().has_value(), "duplicate resume is idempotent");
    check(session.input(input).value_or(false) && session.back().value_or(false),
          "input and Back return the application's handling result");
    check(session.pause().has_value() && session.pause().has_value(), "pause is idempotent");
    check(!session.input(input) && !session.back(), "paused activities do not receive active input");
    check(session.resume().has_value(), "resume from pause does not start again");
    check(session.stop().has_value() && session.stop().has_value(), "stop sequences pause and stop once");
    check(!session.draw(pixels, extent, stride_bytes), "stopped activities cannot draw");
    check(session.resume().has_value(), "resume from stop starts again");
    check(session.destroy().has_value() && session.destroy().has_value(),
          "destroy sequences remaining callbacks and is idempotent");
    check(!session.input(input) && !session.resume() && !session.draw(pixels, extent, stride_bytes),
          "destroyed activities cannot receive later work");
    const std::vector<std::string> expected{
        "create", "draw", "start", "resume", "input", "back", "pause", "resume",
        "pause", "stop", "start", "resume", "pause", "stop", "destroy"};
    check(activity.calls == expected, "complete lifecycle preserves callback order and cardinality");
}

void failure_tests() noexcept {
    RecordingActivity activity;
    testing::fake::State state;
    auto context = integration::ContextAccess::create(state);
    app::ActivitySession<> session(activity, context);
    activity.fail_next = "create";
    const auto failed_create = session.create();
    check(!failed_create && failed_create.error().native_code == 73 &&
              session.state() == app::ActivityState<>::constructed,
          "failed creation preserves native error and incomplete state");
    check(session.create().has_value(), "failed creation can be retried without a stuck callback guard");
    activity.fail_next = "start";
    check(!session.resume() && session.state() == app::ActivityState<>::created,
          "start failure prevents resume");
    activity.fail_next = "resume";
    check(!session.resume() && session.state() == app::ActivityState<>::started,
          "resume failure retains the successfully completed start");
    check(session.resume().has_value(), "resume can be retried from started state");
    activity.fail_next = "pause";
    check(!session.destroy() && session.state() == app::ActivityState<>::resumed,
          "destroy stops at a failed pause");
    activity.fail_next = "stop";
    check(!session.destroy() && session.state() == app::ActivityState<>::paused,
          "destroy retains a completed pause when stop fails");
    activity.fail_next = "destroy";
    check(!session.destroy() && session.state() == app::ActivityState<>::stopped,
          "destroy failure retains a completed stop");
    check(session.destroy().has_value() && session.state() == app::ActivityState<>::destroyed,
          "destruction can retry only the outstanding transition");
}

void reentry_tests() noexcept {
    RecordingActivity activity;
    testing::fake::State state;
    auto context = integration::ContextAccess::create(state);
    app::ActivitySession<> session(activity, context);
    check(session.create().has_value(), "create re-entry test activity");
    activity.on_start_hook = [&]() noexcept {
        check(!session.resume() && !session.destroy(), "callbacks reject recursive lifecycle dispatch");
    };
    check(session.resume().has_value(), "outer transition completes after rejected re-entry");
    std::array<std::byte, 28> pixels{};
    const graphics::Extent<> extent{3, 2};
    constexpr std::size_t stride_bytes = 16;
    activity.fail_next = "draw";
    const auto failed_draw = session.draw(pixels, extent, stride_bytes);
    check(!failed_draw && failed_draw.error().native_code == 73 && session.draw(pixels, extent, stride_bytes).has_value(),
          "callback guard releases after an expected application failure");

    os::Capabilities<> capabilities{os::Capability<>::software_window()};
    check(capabilities.supports(os::Capability<>::software_window()) &&
              !capabilities.supports(os::Capability<>::vulkan()),
          "capabilities advertise only explicitly implemented features");
}

} // namespace

int main() noexcept {
    static_backend_tests();
    lifecycle_tests();
    failure_tests();
    reentry_tests();
    std::cout << "SDK core: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
