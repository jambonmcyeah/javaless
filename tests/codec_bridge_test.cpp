#include <backend/ndk/os/codec.hpp>
#include <backend/ndk/os/parcel.hpp>
#include <sdk/os/codec_abi.hpp>

#include "ndk_host/parcel_test_support.hpp"

#include <android/binder_ibinder.h>
#include <binder/Parcel.h>
#include <binder/Status.h>

#include <array>
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <limits>
#include <span>
#include <string_view>
#include <type_traits>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

using backend::ndk::os::Codec;
using sdk::os::CodecAbi;
using backend::ndk::os::Parcel;

int checks = 0;
int failures = 0;

void check(bool value, const char* description) noexcept {
    ++checks;
    if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s\n", description); }
}

void require(bool value, const char* description) noexcept {
    if (!value) { std::fprintf(stderr, "Fixture failure: %s\n", description); std::terminate(); }
}

[[nodiscard]] core::owned<Parcel> parcel() noexcept {
    auto result = Parcel::create();
    require(bool(result), "Parcel factory");
    return std::move(*result);
}

[[nodiscard]] sdk::os::Codec<>::Configuration fixture_limits() noexcept { return {}; }

[[nodiscard]] core::owned<CodecAbi::Call> context(AParcel* parcel,
        sdk::os::Codec<>::Configuration configuration = {}) noexcept {
    auto result = CodecAbi::Call::create(sdk::os::Parcel<>::borrow(Parcel::borrow(parcel)), configuration);
    require(bool(result), "codec call factory");
    return std::move(*result);
}

void rewind(AParcel* parcel) noexcept { require(AParcel_setDataPosition(parcel, 0) == STATUS_OK, "rewind"); }

[[nodiscard]] std::vector<std::uint8_t> bytes(AParcel* parcel) noexcept {
    const auto size = AParcel_getDataSize(parcel);
    require(size >= 0, "Parcel size");
    std::vector<std::uint8_t> result(static_cast<std::size_t>(size));
    if (size) require(AParcel_marshal(parcel, result.data(), 0, result.size()) == STATUS_OK, "marshal object-free parcel");
    return result;
}

void check_bytes(AParcel* parcel, const android::Parcel& oracle, const char* description) noexcept {
    const auto result = bytes(parcel);
    check(result.size() == oracle.dataSize() && std::equal(result.begin(), result.end(), oracle.data()), description);
}

void test_scalar_wire() noexcept {
    static_assert(core::Reference<Codec::Call>);
    static_assert(!std::is_default_constructible_v<Codec::Status>);
    static_assert(!std::is_constructible_v<Codec::Status, std::int32_t>);
    static_assert(!std::is_convertible_v<Codec::Status, std::int32_t>);
    static_assert(!std::is_copy_constructible_v<core::owned<Codec::Call>>);
    static_assert(sizeof(codec_identity) == 72);
    check(!CodecAbi::Call::create(sdk::os::Parcel<>{}), "null Parcel rejected");
    auto data = parcel();
    auto owner = context(data.get().native_handle());
    auto* call = owner.get().c_handle();
    check(codec_v1_write_i8(call, -100) == CODEC_OK, "write signed byte");
    check(codec_v1_write_u16(call, 0xabcd) == CODEC_OK, "write char");
    check(codec_v1_write_i32(call, -12345) == CODEC_OK, "write i32");
    check(codec_v1_write_i64(call, std::numeric_limits<std::int64_t>::min()) == CODEC_OK, "write i64 minimum");
    check(codec_v1_write_bool(call, 1) == CODEC_OK, "write bool");
    check(codec_v1_write_f32(call, 1.25F) == CODEC_OK, "write float");
    check(codec_v1_write_f64(call, -9.5) == CODEC_OK, "write double");
    android::Parcel oracle;
    require(oracle.writeByte(-100) == android::OK && oracle.writeChar(0xabcd) == android::OK &&
        oracle.writeInt32(-12345) == android::OK && oracle.writeInt64(std::numeric_limits<std::int64_t>::min()) == android::OK &&
        oracle.writeBool(true) == android::OK && oracle.writeFloat(1.25F) == android::OK && oracle.writeDouble(-9.5) == android::OK,
        "AOSP scalar oracle");
    check_bytes(data.get().native_handle(), oracle, "all scalar output bytes match genuine AOSP");
    rewind(data.get().native_handle());
    std::int8_t byte = 0;
    std::uint16_t character = 0;
    std::int32_t integer = 0;
    std::int64_t wide = 0;
    std::uint8_t boolean = 0;
    float single = 0;
    double real = 0;
    check(codec_v1_read_i8(call, &byte) == CODEC_OK && byte == -100, "read signed byte");
    check(codec_v1_read_u16(call, &character) == CODEC_OK && character == 0xabcd, "read char");
    check(codec_v1_read_i32(call, &integer) == CODEC_OK && integer == -12345, "read i32");
    check(codec_v1_read_i64(call, &wide) == CODEC_OK && wide == std::numeric_limits<std::int64_t>::min(), "read i64");
    check(codec_v1_read_bool(call, &boolean) == CODEC_OK && boolean == 1, "read bool");
    check(codec_v1_read_f32(call, &single) == CODEC_OK && single == 1.25F, "read float");
    check(codec_v1_read_f64(call, &real) == CODEC_OK && real == -9.5, "read double");
    std::int32_t remaining = -1;
    check(codec_v1_remaining(call, &remaining) == CODEC_OK && remaining == 0, "reader consumed exact input");
    integer = 42;
    codec_v1_location(call, 19);
    check(codec_v1_read_i32(call, &integer) == CODEC_PARCEL_ERROR && integer == 42, "truncated read preserves output sentinel");
    const auto error = owner.get().result("fixture.IFoo.method");
    check(!error && error.error().code == Codec::Status::parcel_error(), "sticky original error overrides success result");
    check(!error && error.error().source_location == 19 && error.error().operation() == "fixture.IFoo.method", "error retains operation and source identity");
    check(!error && error.error().parcel_error && error.error().parcel_error->code == core::semantic::ParcelErrorCode::out_of_bounds(), "exact Parcel error retained");
    check(codec_v1_write_i32(call, 7) == CODEC_PARCEL_ERROR, "failure blocks subsequent writes");
    check(bool(owner.get().reset()), "explicit reset clears failure");
    check(codec_v1_write_bool(call, 2) == CODEC_INVALID_VALUE, "noncanonical C Boolean rejected");
}

void test_strings_and_arrays() noexcept {
    auto data = parcel();
    auto owner = context(data.get().native_handle());
    auto* call = owner.get().c_handle();
    constexpr char unicode[] = "A\xc3\xa9\xf0\x9f\x8c\x8d";
    const codec_string text{unicode, static_cast<std::int32_t>(sizeof(unicode) - 1)};
    const codec_string null{nullptr, -1};
    const codec_string empty{nullptr, 0};
    const std::array<std::int32_t, 3> integers{-5, 0, 9};
    const codec_i32_array array{integers.data(), static_cast<std::int32_t>(integers.size())};
    const std::array<codec_string, 3> strings{text, null, empty};
    const codec_string_array string_array{strings.data(), static_cast<std::int32_t>(strings.size())};
    check(codec_v1_write_string(call, &text) == CODEC_OK, "write Unicode UTF16-wire string");
    check(codec_v1_write_string(call, &null) == CODEC_OK, "write null string");
    check(codec_v1_write_string(call, &empty) == CODEC_OK, "write empty string");
    check(codec_v1_write_i32_array(call, &array) == CODEC_OK, "write numeric array");
    check(codec_v1_write_string_array(call, &string_array) == CODEC_OK, "write mixed nullable strings");
    rewind(data.get().native_handle());
    codec_string decoded{}, decoded_null{}, decoded_empty{};
    codec_i32_array decoded_array{};
    codec_string_array decoded_strings{};
    check(codec_v1_read_string(call, &decoded) == CODEC_OK && std::string_view(decoded.data, decoded.size) == unicode, "decode Unicode into context-owned UTF8");
    check(codec_v1_read_string(call, &decoded_null) == CODEC_OK && decoded_null.size == -1 && !decoded_null.data, "preserve null string");
    check(codec_v1_read_string(call, &decoded_empty) == CODEC_OK && decoded_empty.size == 0, "preserve empty string");
    check(codec_v1_read_i32_array(call, &decoded_array) == CODEC_OK && decoded_array.size == 3 && std::equal(integers.begin(), integers.end(), decoded_array.data), "numeric array values preserved");
    check(codec_v1_read_string_array(call, &decoded_strings) == CODEC_OK && decoded_strings.size == 3 &&
        decoded_strings.data[1].size == -1 && decoded_strings.data[2].size == 0, "array element nullability preserved");
    check(std::string_view(decoded.data, decoded.size) == unicode, "earlier decoded pointer survives further allocations");
    const auto before = AParcel_getDataPosition(data.get().native_handle());
    check(codec_v1_write_string(call, &decoded) == CODEC_OK, "decoded result can become later write input without reset");
    check(codec_v1_seek(call, before) == CODEC_OK, "explicit bounded seek");
    codec_string copied{};
    check(codec_v1_read_string(call, &copied) == CODEC_OK && std::string_view(copied.data, copied.size) == unicode, "read then write preserves borrowed request values");
}

void test_string8_wire_and_failures() noexcept {
    for (const auto value : {std::string_view(""), std::string_view("a"), std::string_view("four"), std::string_view("snow \xe2\x98\x83")}) {
        auto data = parcel();
        auto owner = context(data.get().native_handle());
        auto* call = owner.get().c_handle();
        const codec_string input{value.data(), static_cast<std::int32_t>(value.size())};
        check(codec_v1_write_string8(call, &input) == CODEC_OK, "write String8");
        android::Parcel oracle;
        require(oracle.writeString8(value.data(), value.size()) == android::OK, "genuine String8 oracle");
        check_bytes(data.get().native_handle(), oracle, "String8 bytes and padding match AOSP");
        rewind(data.get().native_handle());
        codec_string output{};
        check(codec_v1_read_string8(call, &output) == CODEC_OK && std::string_view(output.data, output.size) == value, "String8 decoded independently of UTF16 framing");
    }
    auto data = parcel();
    auto owner = context(data.get().native_handle());
    auto* call = owner.get().c_handle();
    const codec_string null{nullptr, -1};
    check(codec_v1_write_string8(call, &null) == CODEC_OK, "String8 null write");
    rewind(data.get().native_handle());
    codec_string output{};
    check(codec_v1_read_string8(call, &output) == CODEC_OK && output.size == -1, "String8 null read");
    rewind(data.get().native_handle());
    require(AParcel_writeInt32(data.get().native_handle(), 3) == STATUS_OK, "bad String8 length");
    require(AParcel_writeInt32(data.get().native_handle(), 0x41636261) == STATUS_OK, "missing String8 terminator");
    rewind(data.get().native_handle());
    check(codec_v1_read_string8(call, &output) == CODEC_INVALID_VALUE, "String8 unterminated payload rejected");
    require(bool(owner.get().reset()), "reset");
    rewind(data.get().native_handle());
    require(AParcel_writeInt32(data.get().native_handle(), 1000) == STATUS_OK, "oversized String8 length");
    rewind(data.get().native_handle());
    check(codec_v1_read_string8(call, &output) == CODEC_PARCEL_ERROR, "String8 truncation rejected before allocation");
}

void test_owned_string_copy() noexcept {
    auto data = parcel();
    auto* native = data.get().native_handle();
    require(AParcel_writeInt32(native, 37) == STATUS_OK, "copy string Parcel sentinel");
    const auto before = bytes(native);
    const auto position = AParcel_getDataPosition(native);
    auto owner = context(native);
    auto* call = owner.get().c_handle();
    constexpr std::string_view expected = "A\xc3\xa9\xf0\x9f\x8c\x8d";
    std::array<char, expected.size()> source{};
    std::copy(expected.begin(), expected.end(), source.begin());
    codec_string input{source.data(), static_cast<std::int32_t>(source.size())};
    codec_string output{};
    check(codec_v1_copy_string(call, &input, &output) == CODEC_OK &&
        output.data != input.data && std::string_view(output.data, output.size) == expected &&
        output.data[output.size] == '\0', "copy owns exact Unicode bytes with a terminator");
    source.fill('x');
    check(std::string_view(output.data, output.size) == expected, "copied text outlives source mutations");
    const auto* previous = output.data;
    check(codec_v1_copy_string(call, &output, &output) == CODEC_OK &&
        output.data != previous && std::string_view(output.data, output.size) == expected,
        "copy accepts aliased input and output, including an earlier call-owned view");
    check(AParcel_getDataPosition(native) == position && bytes(native) == before,
        "copy changes neither Parcel data nor cursor");

    const codec_string null{nullptr, -1};
    const codec_string empty{nullptr, 0};
    sdk::os::Codec<>::Configuration empty_limits = fixture_limits();
    empty_limits.max_total_bytes = 1;
    empty_limits.max_string_bytes = 0;
    empty_limits.max_allocations = 0;
    auto empty_owner = context(native, empty_limits);
    auto* empty_call = empty_owner.get().c_handle();
    check(codec_v1_copy_string(empty_call, &null, &output) == CODEC_OK &&
        output.data == nullptr && output.size == -1, "null copy allocates no storage");
    check(codec_v1_copy_string(empty_call, &empty, &output) == CODEC_OK &&
        output.size == 0 && output.data && output.data[0] == '\0', "empty copy remains distinct without allocating");

    const codec_string text{expected.data(), static_cast<std::int32_t>(expected.size())};
    sdk::os::Codec<>::Configuration exact_limits = fixture_limits();
    exact_limits.max_string_bytes = expected.size();
    exact_limits.max_total_bytes = expected.size() + 1;
    exact_limits.max_allocations = 1;
    auto exact_owner = context(native, exact_limits);
    check(codec_v1_copy_string(exact_owner.get().c_handle(), &text, &output) == CODEC_OK,
        "copy succeeds at exact string, aggregate, and allocation limits");

    std::array<sdk::os::Codec<>::Configuration, 3> limits{fixture_limits(), fixture_limits(), fixture_limits()};
    limits[0].max_string_bytes = expected.size() - 1;
    limits[1].max_total_bytes = expected.size();
    limits[1].max_string_bytes = expected.size();
    limits[2].max_allocations = 0;
    constexpr std::array messages{
        "copy enforces UTF8 byte limit", "copy includes terminator in aggregate budget", "copy enforces allocation count"};
    constexpr codec_string sentinel{"kept", 4};
    for (std::size_t index = 0; index < limits.size(); ++index) {
        auto limited = context(native, limits[index]);
        output = sentinel;
        auto* bounded = limited.get().c_handle();
        check(codec_v1_copy_string(bounded, &text, &output) == CODEC_LIMIT_EXCEEDED &&
            output.data == sentinel.data && output.size == sentinel.size, messages[index]);
        check(codec_v1_copy_string(bounded, &null, &output) == CODEC_LIMIT_EXCEEDED &&
            output.data == sentinel.data, "copy retains first failure and leaves output unchanged");
    }
    for (const bool allocation_count : {false, true}) {
        sdk::os::Codec<>::Configuration cumulative = fixture_limits();
        cumulative.max_string_bytes = expected.size();
        cumulative.max_total_bytes = allocation_count ? 64 : 2 * (expected.size() + 1) - 1;
        cumulative.max_allocations = allocation_count ? 1 : 64;
        auto limited = context(native, cumulative);
        auto* bounded = limited.get().c_handle();
        require(codec_v1_copy_string(bounded, &text, &output) == CODEC_OK, "first bounded copy");
        output = sentinel;
        check(codec_v1_copy_string(bounded, &text, &output) == CODEC_LIMIT_EXCEEDED &&
            output.data == sentinel.data, "repeated copies share context storage budgets");
        require(bool(limited.get().reset()), "release copied storage and reset budget");
        check(codec_v1_copy_string(bounded, &text, &output) == CODEC_OK,
            "reset restores copy storage budget");
    }

    const std::array malformed{
        codec_string{nullptr, -2}, codec_string{nullptr, 1},
        codec_string{"non-null", -1}};
    for (const auto& invalid : malformed) {
        require(bool(owner.get().reset()), "reset copy failure");
        output = sentinel;
        check(codec_v1_copy_string(call, &invalid, &output) == CODEC_INVALID_ARGUMENT &&
            output.data == sentinel.data && output.size == sentinel.size, "malformed copy view rejected atomically");
    }
    require(bool(owner.get().reset()), "reset copy failure");
    output = sentinel;
    check(codec_v1_copy_string(call, nullptr, &output) == CODEC_INVALID_ARGUMENT &&
        output.data == sentinel.data, "copy rejects absent input");
    require(bool(owner.get().reset()), "reset copy failure");
    check(codec_v1_copy_string(call, &text, nullptr) == CODEC_INVALID_ARGUMENT,
        "copy rejects absent output");
    check(codec_v1_copy_string(nullptr, &text, &output) == CODEC_INVALID_ARGUMENT,
        "copy rejects absent context");
    check(AParcel_getDataPosition(native) == position && bytes(native) == before,
        "copy failures leave Parcel bytes and cursor unchanged");
}

void test_limits_and_unknown_errors() noexcept {
    auto data = parcel();
    sdk::os::Codec<>::Configuration limits = fixture_limits();
    limits.max_total_bytes = 8;
    limits.max_string_bytes = 8;
    limits.max_array_elements = 4;
    limits.max_depth = 2;
    auto owner = context(data.get().native_handle(), limits);
    auto* call = owner.get().c_handle();
    void* memory = nullptr;
    check(codec_v1_allocate(call, 2, sizeof(std::int32_t), alignof(std::int32_t), &memory) == CODEC_OK, "bounded allocation succeeds at budget");
    check(memory && static_cast<std::int32_t*>(memory)[0] == 0 && static_cast<std::int32_t*>(memory)[1] == 0, "output allocation zero initialized");
    memory = reinterpret_cast<void*>(1);
    check(codec_v1_allocate(call, 1, 1, 1, &memory) == CODEC_LIMIT_EXCEEDED && memory == reinterpret_cast<void*>(1), "aggregate memory budget and output atomicity");
    check(bool(owner.get().reset()), "reset releases allocation budget");
    check(codec_v1_allocate(call, std::numeric_limits<std::uint64_t>::max(), 2, 1, &memory) == CODEC_LIMIT_EXCEEDED, "allocation multiplication overflow rejected");
    require(bool(owner.get().reset()), "reset");
    check(codec_v1_allocate(call, 1, 4, 3, &memory) == CODEC_INVALID_ARGUMENT, "invalid allocation alignment rejected");
    require(bool(owner.get().reset()), "reset");
    check(codec_v1_enter(call) == CODEC_OK && codec_v1_enter(call) == CODEC_OK &&
        codec_v1_enter(call) == CODEC_LIMIT_EXCEEDED, "nesting depth bounded");
    require(bool(owner.get().reset()), "reset");
    check(codec_v1_check_count(call, -2, 4) == CODEC_INVALID_VALUE, "invalid negative count rejected");
    require(bool(owner.get().reset()), "reset");
    check(codec_v1_check_count(call, 3, 4) == CODEC_LIMIT_EXCEEDED, "count byte budget checked before allocation");
    require(bool(owner.get().reset()), "reset");
    constexpr codec_status future_status = -20001;
    check(codec_v1_fail(call, future_status, 7) == future_status, "future ABI failure remains unchanged");
    const auto error = owner.get().result("future operation");
    check(!error && error.error().code == Codec::Status::invalid_abi() && error.error().native_status == future_status && error.error().source_location == 7, "unknown ABI status retained as a diagnostic beside the closed invalid-ABI factory");
    std::array<char, Codec::Error::max_operation_bytes + 1> long_name{};
    long_name.fill('a');
    const auto bounded = owner.get().result(std::string_view(long_name.data(), long_name.size()));
    long_name.fill('b');
    check(!bounded && bounded.error().operation().size() == Codec::Error::max_operation_bytes &&
        bounded.error().operation_truncated() && bounded.error().operation().front() == 'a',
        "bounded diagnostic owns operation bytes and explicitly reports truncation");
    static_assert(std::is_nothrow_copy_constructible_v<Codec::Error>);
    limits.max_steps = 2;
    auto limited = context(data.get().native_handle(), limits);
    check(codec_v1_step(limited.get().c_handle()) == CODEC_OK &&
        codec_v1_step(limited.get().c_handle()) == CODEC_OK &&
        codec_v1_step(limited.get().c_handle()) == CODEC_LIMIT_EXCEEDED, "pure control-flow steps bounded");
}

void test_resource_ownership() noexcept {
    auto data = parcel();
    auto owner = context(data.get().native_handle());
    auto* call = owner.get().c_handle();
    auto* binder = testing::ndk_host::create_binder();
    const auto baseline = testing::ndk_host::live_binders();
    require(binder != nullptr, "host Binder fixture");
    require(AParcel_writeStrongBinder(data.get().native_handle(), binder) == STATUS_OK, "seed real native Binder fixture");
    const int descriptor = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    require(descriptor >= 0, "file descriptor fixture");
    check(codec_v1_write_parcel_fd(call, descriptor) == CODEC_OK, "write duplicated ParcelFileDescriptor");
    check(codec_v1_write_parcel_fd(call, -1) == CODEC_OK, "write null ParcelFileDescriptor");
    rewind(data.get().native_handle());
    codec_binder* decoded = nullptr;
    std::int32_t returned_fd = -1, null_fd = 42;
    check(codec_v1_read_binder(call, &decoded) == CODEC_OK && decoded, "read owns Binder reference");
    check(testing::ndk_host::live_binders() == baseline + 1, "decoded Binder owner retained by context");
    auto destination = parcel();
    auto destination_call = context(destination.get().native_handle());
    check(codec_v1_write_binder(destination_call.get().c_handle(), decoded) == CODEC_OK,
        "opaque frontend Binder handle writes into another live call without exposing AIBinder");
    check(codec_v1_read_parcel_fd(call, &returned_fd) == CODEC_OK && returned_fd >= 0 && returned_fd != descriptor, "read owns independent file descriptor");
    check(codec_v1_read_parcel_fd(call, &null_fd) == CODEC_OK && null_fd == -1, "read preserves null file descriptor");
    check(::fcntl(returned_fd, F_GETFD) >= 0, "decoded fd usable before reset");
    require(bool(owner.get().reset()), "resource reset");
    check(testing::ndk_host::live_binders() == baseline, "reset releases Binder result");
    errno = 0;
    check(::fcntl(returned_fd, F_GETFD) == -1 && errno == EBADF, "reset closes acquired fd");
    check(::fcntl(descriptor, F_GETFD) >= 0, "writing borrows caller fd");
    rewind(data.get().native_handle());
    require(codec_v1_read_binder(call, &decoded) == CODEC_OK, "reread Binder");
    require(codec_v1_read_parcel_fd(call, &returned_fd) == CODEC_OK, "reread fd");
    check(codec_v1_fail(call, CODEC_INVALID_VALUE, 91) == CODEC_INVALID_VALUE, "simulated later field failure");
    check(testing::ndk_host::live_binders() == baseline && ::fcntl(returned_fd, F_GETFD) == -1, "partial decode failure releases all acquired resources");
    rewind(data.get().native_handle());
    auto bounded = context(data.get().native_handle(), {.max_allocations = 0});
    auto* sentinel = reinterpret_cast<codec_binder*>(std::uintptr_t{1});
    decoded = sentinel;
    check(codec_v1_read_binder(bounded.get().c_handle(), &decoded) == CODEC_LIMIT_EXCEEDED &&
        decoded == sentinel && testing::ndk_host::live_binders() == baseline,
        "opaque handle allocation failure releases its native Binder and preserves the output sentinel");
    AIBinder_decStrong(binder);
    require(::close(descriptor) == 0, "close original descriptor");
}

void test_remote_status() noexcept {
    auto data = parcel();
    auto owner = context(data.get().native_handle());
    auto* call = owner.get().c_handle();
    check(codec_v1_write_status(call) == CODEC_OK, "write successful reply status");
    rewind(data.get().native_handle());
    check(codec_v1_read_status(call) == CODEC_OK, "read successful reply status");
    rewind(data.get().native_handle());
    AStatus* failure = AStatus_fromServiceSpecificError(1234);
    require(failure != nullptr, "remote status fixture");
    require(AParcel_writeStatusHeader(data.get().native_handle(), failure) == STATUS_OK, "write service-specific exception");
    AStatus_delete(failure);
    rewind(data.get().native_handle());
    check(codec_v1_read_status(call) == CODEC_REMOTE_EXCEPTION, "remote exception is a failure");
    const auto error = owner.get().result("service method");
    check(!error && error.error().exception_code == android::binder::Status::EX_SERVICE_SPECIFIC &&
        error.error().service_specific_error == 1234 && error.error().code == Codec::Status::remote_exception(),
        "service-specific error and exception identity preserved");
}

codec_status changes_output(codec_call*, std::int32_t* value) noexcept {
    *value = 81;
    return CODEC_OK;
}

codec_status fails_then_reports_success(codec_call* call, std::int32_t*) noexcept {
    (void)codec_v1_fail(call, CODEC_INVALID_VALUE, 37);
    return CODEC_OK;
}

void test_component_and_frontend() noexcept {
    static_assert(backend::contracts::os::Codec::Provider<testing::codec_ndk::Provider>);
    static_assert(backend::contracts::os::Codec::Invocation<CodecAbi::Call,
        decltype(&codec_v1_read_i32), std::int32_t>);
    static_assert(backend::contracts::os::Codec::Invocation<CodecAbi::Call,
        decltype(&codec_v1_read_i32), std::int32_t>);
    static_assert(std::same_as<decltype(std::declval<sdk::os::Codec<>::Call>().result("test")),
        std::expected<void, Codec::Error>>);
    CodecAbi::Call empty;
    std::int32_t value = 13;
    auto absent = empty.invoke(&changes_output, value, "empty call");
    check(!absent && absent.error().code == Codec::Status::invalid_argument() && value == 13,
        "empty native call rejects before entry execution");
    empty.release();
    empty.release();

    auto data = parcel();
    auto frontend = CodecAbi::Call::create(sdk::os::Parcel<>::borrow(data.get()));
    require(bool(frontend), "native frontend call");
    auto written = data.get().write_i32(61);
    require(bool(written), "native frontend scalar fixture");
    rewind(data.get().native_handle());
    check(bool(frontend->get().invoke(&codec_v1_read_i32, value, "read scalar")) && value == 61,
        "SDK call uses selected native Parcel through the portable invocation seam");
    codec_status (*missing)(codec_call*, std::int32_t*) noexcept = nullptr;
    const auto unavailable = frontend->get().invoke(missing, value, "missing entry");
    check(!unavailable && unavailable.error().code == Codec::Status::invalid_abi(),
        "missing native entry records a typed invalid-ABI failure");
    check(!frontend->get().invoke(&changes_output, value, "after missing entry") && value == 61,
        "sticky native failure prevents subsequent entry side effects");
    require(bool(frontend->get().reset()), "reset frontend call");
    const auto hidden = frontend->get().invoke(&fails_then_reports_success, value, "hidden native failure");
    check(!hidden && hidden.error().code == Codec::Status::invalid_value() && hidden.error().source_location == 37,
        "recorded native failure overrides an entry's apparent success");

    auto native = context(data.get().native_handle());
    codec_string name{};
    constexpr codec_string input{"decoded operation name", 22};
    require(codec_v1_copy_string(native.get().c_handle(), &input, &name) == CODEC_OK,
        "call-owned operation diagnostic fixture");
    const auto released_name = native.get().invoke(&fails_then_reports_success, value,
        std::string_view{name.data, static_cast<std::size_t>(name.size)});
    check(!released_name && released_name.error().operation() == "decoded operation name",
        "typed invocation captures diagnostics before failure releases decoded storage");
}

void test_retained_descriptor_budget() noexcept {
    auto data = parcel();
    const std::array<std::optional<std::string_view>, 2> input{std::string_view{"x"}, std::nullopt};
    require(bool(data.get().write_string_array(std::span<const std::optional<std::string_view>>{input})),
        "string descriptor budget fixture");
    constexpr std::size_t decoded_bytes = 2; // The one non-null string and its NUL.
    constexpr std::size_t typed_bytes = input.size() * sizeof(std::optional<std::string_view>) + decoded_bytes;
    constexpr std::size_t abi_bytes = input.size() * sizeof(codec_string);
    sdk::os::Codec<>::Configuration configuration;
    configuration.max_total_bytes = typed_bytes;
    configuration.max_string_bytes = 1;
    {
        rewind(data.get().native_handle());
        const Codec::Limits limits{configuration.max_total_bytes, configuration.max_string_bytes,
            configuration.max_array_elements, configuration.max_allocations, configuration.max_resources,
            configuration.max_depth, configuration.max_steps};
        auto typed = Codec::Call::create(data.get(), limits);
        require(bool(typed), "typed descriptor context");
        const auto result = typed->get().read_string_array();
        check(result && *result && (*result)->size() == 2 && (**result)[0] == "x" && !(**result)[1],
            "typed string array fits exactly one descriptor array plus retained string bytes");
    }
    rewind(data.get().native_handle());
    auto insufficient = context(data.get().native_handle(), configuration);
    const codec_string_array sentinel{reinterpret_cast<const codec_string*>(std::uintptr_t{1}), 19};
    auto output = sentinel;
    check(codec_v1_read_string_array(insufficient.get().c_handle(), &output) == CODEC_LIMIT_EXCEEDED &&
        output.data == sentinel.data && output.size == sentinel.size,
        "C descriptor conversion charges retained storage and preserves output on budget failure");
    check(!insufficient.get().result("descriptor conversion"), "C conversion failure remains sticky");
    configuration.max_total_bytes += abi_bytes;
    rewind(data.get().native_handle());
    auto exact = context(data.get().native_handle(), configuration);
    check(codec_v1_read_string_array(exact.get().c_handle(), &output) == CODEC_OK && output.size == 2 &&
        output.data[0].size == 1 && output.data[0].data[0] == 'x' && output.data[1].size == -1,
        "C string array fits exactly typed storage plus one ABI descriptor array");
    void* extra = reinterpret_cast<void*>(std::uintptr_t{1});
    check(codec_v1_allocate(exact.get().c_handle(), 1, 1, 1, &extra) == CODEC_LIMIT_EXCEEDED &&
        extra == reinterpret_cast<void*>(std::uintptr_t{1}),
        "every retained descriptor byte contributes to the total limit");
}

} // namespace

int main() noexcept {
    test_scalar_wire();
    test_strings_and_arrays();
    test_string8_wire_and_failures();
    test_owned_string_copy();
    test_limits_and_unknown_errors();
    test_resource_ownership();
    test_remote_status();
    test_component_and_frontend();
    test_retained_descriptor_budget();
    check(testing::ndk_host::live_parcels() == 0 && testing::ndk_host::live_binders() == 0, "all test resources released");
    std::printf("Codec bridge: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
