#include <sdk/os/codec_abi.hpp>

#include <array>
#include <cstdio>
#include <exception>
#include <limits>
#include <type_traits>

namespace {

namespace fixture = testing::portable_codec;
namespace contract = backend::contracts::os::Codec;
using Native = fixture::Codec;
using Frontend = sdk::os::Codec<>;
using Abi = sdk::os::CodecAbi;

int checks = 0;
int failures = 0;
int entries = 0;

void check(bool value, const char* message) noexcept {
    ++checks;
    if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
}

void require(bool value) noexcept { if (!value) std::terminate(); }

codec_status increment(codec_call* call, std::int32_t* value) noexcept {
    ++entries;
    const auto read = codec_v1_read_i32(call, value);
    if (read != CODEC_OK) return read;
    ++*value;
    return codec_v1_write_i32(call, *value);
}

codec_status reject(codec_call* call, std::int32_t*) noexcept {
    ++entries;
    return codec_v1_fail(call, CODEC_INVALID_VALUE, 0);
}

// These negative fixtures change one operation from the complete fake Call.
// The missing exception specification is intentional contract-test input.
struct ThrowingCall : Native::Call {
    bool valid() const;
};
struct WrongErrorCall : Native::Call {
    std::expected<void, core::semantic::ParcelError> reset() const noexcept;
};
struct MissingRead : Native::Call { std::expected<std::int32_t, Native::Error> read_i32() const noexcept = delete; };
struct ThrowingInvocation {
    void release() noexcept;
    std::expected<void, Native::Error> result(std::string_view) const noexcept;
    std::expected<void, Native::Error> invoke(decltype(&increment), std::int32_t&, std::string_view) const;
};
struct WrongInvocation {
    void release() noexcept;
    std::expected<void, Native::Error> result(std::string_view) const noexcept;
    std::expected<void, core::semantic::ParcelError> invoke(
        decltype(&increment), std::int32_t&, std::string_view) const noexcept;
};
struct MissingParcel { using Codec = Native; };
struct InvalidCodec { using Codec = int; using Parcel = fixture::Parcel; };
struct MissingCodec { using Parcel = fixture::Parcel; };

template<class Provider>
concept HasFrontend = requires { typename sdk::os::Codec<Provider>; };

template<class Call, class Entry>
concept AcceptsEntry = requires(Call call, Entry entry, std::int32_t& value) {
    { call.invoke(entry, value, "test") } noexcept;
};

static_assert(contract::Provider<fixture::Provider>);
static_assert(contract::Call<Native::Call, Native>);
static_assert(contract::Call<Frontend::Call, Native>);
static_assert(contract::Invocation<Abi::Call, decltype(&increment), std::int32_t>);
static_assert(std::same_as<decltype(std::declval<Frontend::Call>().result("test")),
    std::expected<void, Native::Error>>);
static_assert(!std::is_copy_constructible_v<core::owned<Frontend::Call>>);
static_assert(!contract::Call<ThrowingCall, Native>);
static_assert(!contract::Call<WrongErrorCall, Native>);
static_assert(!contract::Call<MissingRead, Native>);
static_assert(!contract::Invocation<ThrowingInvocation, decltype(&increment), std::int32_t>);
static_assert(!contract::Invocation<WrongInvocation, decltype(&increment), std::int32_t>);
static_assert(!HasFrontend<MissingParcel> && !HasFrontend<MissingCodec> && !HasFrontend<InvalidCodec>);
static_assert(!AcceptsEntry<Abi::Call, int (*)(std::int32_t&) noexcept>);

void test_portable_call() noexcept {
    const int released_parcels = fixture::parcel_releases;
    const int released_calls = fixture::call_releases;
    auto parcel = sdk::os::Parcel<>::obtain();
    require(bool(parcel));
    {
        auto owner = Abi::Call::create(parcel->get());
        require(bool(owner));
        auto call = owner->get();
        check(call.valid(), "portable factory accepts the public SDK Parcel view");
        {
            const auto alias = call;
            check(alias.valid(), "ordinary copy preserves call identity");
        }
        check(fixture::call_releases == released_calls, "borrowed view copies do not release the context");
        const auto& bounds = Native::observed_limits;
        check(bounds.max_total_bytes == 16 * 1024 * 1024 && bounds.max_string_bytes == 1024 * 1024 &&
            bounds.max_array_elements == 65536 && bounds.max_allocations == 4096 &&
            bounds.max_resources == 256 && bounds.max_depth == 64 && bounds.max_steps == 65536,
            "frontend supplies every explicit native bound");
        std::int32_t value = 5;
        check(bool(call.invoke(&increment, value, "increment")) && value == 43,
            "portable entry executes through the actual constrained frontend method");
        auto failed = call.invoke(&reject, value, "reject");
        check(!failed && failed.error().code == Native::Status::invalid_value() &&
            failed.error().operation() == "reject", "exact independent backend error and operation survive forwarding");
        const int attempted = entries;
        auto sticky = call.invoke(&increment, value, "after failure");
        check(!sticky && entries == attempted && value == 43, "sticky failure blocks later entry execution");
        check(bool(call.reset()) && bool(call.invoke(&increment, value, "after reset")) && value == 44,
            "explicit reset permits a new operation");
        auto moved = std::move(*owner);
        check(!owner->get().valid() && moved.get().valid(), "owner move transfers the sole release obligation");
    }
    check(fixture::call_releases == released_calls + 1, "context owner releases exactly once");
    check(fixture::parcel_releases == released_parcels, "context release never releases the borrowed Parcel");
}

void test_empty_and_configuration() noexcept {
    Abi::Call empty;
    std::int32_t value = 9;
    const int attempted = entries;
    check(!empty.valid() && !empty.reset() && !empty.result("empty"), "empty view reports recoverable failures");
    check(!empty.invoke(&increment, value, "empty") && value == 9 && entries == attempted,
        "empty call never executes an entry or changes its output");
    empty.release();
    empty.release();
    auto parcel = sdk::os::Parcel<>::obtain();
    require(bool(parcel));
    std::array<Frontend::Configuration, 7> invalid{};
    invalid[0].max_total_bytes = 0;
    invalid[1].max_total_bytes = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) + 1;
    invalid[2].max_string_bytes = invalid[2].max_total_bytes + 1;
    invalid[3].max_array_elements = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) + 1;
    invalid[4].max_depth = 0;
    invalid[5].max_steps = 0;
    invalid[6].max_depth = invalid[6].max_steps + 1;
    const int factories = fixture::call_creations;
    for (const auto& configuration : invalid) {
        auto rejected = Frontend::Call::create(parcel->get(), configuration);
        check(!rejected && rejected.error().code == Native::Status::invalid_argument(),
            "invalid configuration returns the component's exact status type");
    }
    check(fixture::call_creations == factories, "configuration validation precedes native resource acquisition");
    Frontend::Configuration bounded;
    bounded.max_string_bytes = 0;
    bounded.max_array_elements = 0;
    bounded.max_allocations = 0;
    bounded.max_resources = 0;
    check(bool(Frontend::Call::create(parcel->get(), bounded)), "zero optional resource budgets are explicit and valid");
    auto missing = Frontend::Call::create(sdk::os::Parcel<>{});
    check(!missing && missing.error().operation() == "create fake call", "native factory failures retain their diagnostics");
}

} // namespace

int main() noexcept {
    test_portable_call();
    test_empty_and_configuration();
    std::printf("Codec frontend: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
