#include "tests/aidl_codegen/exercise_bindings.hpp"

#include <sdk/os/codec_abi.hpp>

#include <concepts>
#include <cstdio>
#include <expected>
#include <string_view>

namespace {

namespace generated = fixture::generated::nexercise;
using Request = codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_request;
using Native = testing::portable_codec::Codec;

int checks = 0;
int failures = 0;
int entries = 0;

bool check(bool value, const char* message) noexcept {
    ++checks;
    if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
    return value;
}

// These stand in for emitted module entry points. They exercise the stable C
// facade against the independent portable provider, without any NDK handles.
codec_status write_request(codec_call* call, const Request* value) noexcept {
    ++entries;
    return codec_v1_write_i32(call, value->f_nleft + value->f_nright);
}

codec_status read_request(codec_call* call, Request* value) noexcept {
    ++entries;
    const auto status = codec_v1_read_i32(call, &value->f_nleft);
    if (status != CODEC_OK) return status;
    value->f_nright = 7;
    return CODEC_OK;
}

codec_status reject_request(codec_call* call, Request* value) noexcept {
    ++entries;
    value->f_nleft = 99;
    return codec_v1_fail(call, CODEC_INVALID_VALUE, 53);
}

static_assert(std::same_as<decltype(generated::njl_2efixture_2eIExercise_ncompare_read_request(
    &read_request, sdk::os::CodecAbi::Call{})), std::expected<Request, Native::Error>>);
static_assert(std::same_as<decltype(generated::njl_2efixture_2eIExercise_ncompare_write_request(
    &write_request, sdk::os::CodecAbi::Call{}, Request{})), std::expected<void, Native::Error>>);

void generated_calls() noexcept {
    auto parcel = sdk::os::Parcel<>::obtain();
    if (!check(bool(parcel), "independent provider creates the frontend Parcel")) return;
    auto owner = sdk::os::CodecAbi::Call::create(parcel->get());
    if (!check(bool(owner), "selected frontend creates the C ABI call")) return;
    const auto call = owner->get();

    const Request request{4, 7};
    const auto written = generated::njl_2efixture_2eIExercise_ncompare_write_request(
        &write_request, call, request);
    check(bool(written) && entries == 1, "generated const-payload writer invokes the selected entry once");

    const auto read = generated::njl_2efixture_2eIExercise_ncompare_read_request(&read_request, call);
    check(read && read->f_nleft == 11 && read->f_nright == 7 && entries == 2,
          "generated reader returns the value filled through the frontend C ABI");

    const auto rejected = generated::njl_2efixture_2eIExercise_ncompare_read_request(&reject_request, call);
    check(!rejected && rejected.error().code == Native::Status::invalid_value() &&
          rejected.error().source_location == 53,
          "generated reader preserves the selected provider's exact failure and source location");
    check(!rejected && rejected.error().operation() == "jl.fixture.IExercise.compare:read_request",
          "generated semantic operation supplies the failure context");

    const auto skipped = generated::njl_2efixture_2eIExercise_ncompare_read_request(&read_request, call);
    check(!skipped && entries == 3, "sticky failure prevents another generated entry from running");
    check(bool(call.reset()), "explicit reset permits reuse of the frontend call");
    const auto missing = generated::njl_2efixture_2eIExercise_ncompare_read_request(nullptr, call);
    check(!missing && missing.error().code == Native::Status::invalid_abi() && entries == 3,
          "missing generated entry returns a typed ABI error without invocation");

    const auto empty = generated::njl_2efixture_2eIExercise_ncompare_read_request(
        &read_request, sdk::os::CodecAbi::Call{});
    check(!empty && empty.error().code == Native::Status::invalid_argument() && entries == 3,
          "empty frontend calls fail before entering generated code");
}

} // namespace

int main() noexcept {
    generated_calls();
    std::printf("Generated frontend calls: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
