#include "client_rect_codec_fixture.hpp"

#include "android17_rect_bindings.h"
#include "backend/android17/os/parcel/parcel_reader.hpp"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

// Test-only counterpart of the opaque C handle. It never crosses an Android
// process boundary and is never linked into a production target. The runtime
// bridge's actual AParcel ownership/allocation tests use tests/ndk_host instead.
struct javaless_codec_call {
    const AParcel* parcel = nullptr;
    javaless_codec_status status = JAVALESS_CODEC_OK;
    std::uint32_t location = 0;
    std::uint32_t steps = 0;
    std::uint32_t depth = 0;
};

namespace {
namespace codec = backend::android17::os::detail;
using Rect = javaless_codec_v1_nandroid17_5frect_nandroid_2egraphics_2eRect;
using ReadEntry = decltype(&javaless_codec_v1_nandroid17_5frect_nandroid_2egraphics_2eRect_read_value);
constexpr std::uint32_t max_steps = 1024;
constexpr std::uint32_t max_depth = 16;
constexpr unsigned byte_bits = 8;
core::owned<codec::CodecModule> installed;
ReadEntry read_entry = nullptr;
std::size_t calls = 0;

[[nodiscard]] javaless_codec_status check(javaless_codec_call* call) noexcept {
    if (!call || !call->parcel) return JAVALESS_CODEC_INVALID_ARGUMENT;
    if (call->status != JAVALESS_CODEC_OK) return call->status;
    if (call->steps == max_steps) call->status = JAVALESS_CODEC_LIMIT_EXCEEDED;
    else ++call->steps;
    return call->status;
}

} // namespace

extern "C" {

javaless_codec_status javaless_codec_v1_status(const javaless_codec_call* call) noexcept {
    return call ? call->status : JAVALESS_CODEC_INVALID_ARGUMENT;
}

javaless_codec_status javaless_codec_v1_fail(javaless_codec_call* call, javaless_codec_status status,
                                           std::uint32_t location) noexcept {
    if (!call) return JAVALESS_CODEC_INVALID_ARGUMENT;
    if (call->status == JAVALESS_CODEC_OK) {
        call->status = status;
        call->location = location;
    }
    return call->status;
}

void javaless_codec_v1_location(javaless_codec_call* call, std::uint32_t location) noexcept {
    if (call) call->location = location;
}

javaless_codec_status javaless_codec_v1_enter(javaless_codec_call* call) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (call->depth == max_depth) return javaless_codec_v1_fail(call, JAVALESS_CODEC_LIMIT_EXCEEDED, call->location);
    ++call->depth;
    return JAVALESS_CODEC_OK;
}

void javaless_codec_v1_leave(javaless_codec_call* call) noexcept {
    if (call && call->depth) --call->depth;
}

javaless_codec_status javaless_codec_v1_step(javaless_codec_call* call) noexcept { return check(call); }

javaless_codec_status javaless_codec_v1_read_i32(javaless_codec_call* call, std::int32_t* value) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    if (!value) return javaless_codec_v1_fail(call, JAVALESS_CODEC_INVALID_ARGUMENT, call->location);
    if (AParcel_readInt32(call->parcel, value) != STATUS_OK)
        return javaless_codec_v1_fail(call, JAVALESS_CODEC_PARCEL_ERROR, call->location);
    return JAVALESS_CODEC_OK;
}

javaless_codec_status javaless_codec_v1_write_i32(javaless_codec_call* call, std::int32_t value) noexcept {
    if (const auto status = check(call); status != JAVALESS_CODEC_OK) return status;
    auto* parcel = const_cast<AParcel*>(call->parcel);
    if (parcel->position < 0 || parcel->position > std::numeric_limits<std::int32_t>::max() - static_cast<std::int32_t>(sizeof(value)))
        return javaless_codec_v1_fail(call, JAVALESS_CODEC_INVALID_ARGUMENT, call->location);
    const auto position = static_cast<std::size_t>(parcel->position);
    if (parcel->bytes.size() < position + sizeof(value)) parcel->bytes.resize(position + sizeof(value));
    const auto bits = static_cast<std::uint32_t>(value);
    for (std::size_t index = 0; index < sizeof(value); ++index)
        parcel->bytes[position + index] = static_cast<std::uint8_t>(bits >> (index * byte_bits));
    parcel->position += sizeof(value);
    return JAVALESS_CODEC_OK;
}

} // extern "C"

namespace tests {

std::expected<void, codec::CodecModuleError> install_client_rect_codec_fixture(std::string_view artifact_path) noexcept {
    std::ifstream input(std::string{artifact_path}, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
    auto artifact = codec::decode_codec_artifact(bytes);
    if (!artifact) return std::unexpected(std::move(artifact.error()));
    auto file = codec::seal_codec_artifact(*artifact);
    if (!file) return std::unexpected(std::move(file.error()));
    auto module = codec::CodecModule::load(*artifact, (*file)->descriptor(), javaless_codec_v1_nandroid17_5frect_schema_id);
    if (!module) return std::unexpected(std::move(module.error()));
    const auto entry = reinterpret_cast<ReadEntry>((*module)->entry(
        "javaless_codec_v1_nandroid17_5frect_nandroid_2egraphics_2eRect_read_value"));
    if (!entry) return std::unexpected(codec::CodecModuleError{codec::CodecModuleErrorCode::missing_symbol(),
        "client Rect fixture", "generated Rect reader is absent"});
    installed = std::move(*module);
    read_entry = entry;
    return {};
}

std::size_t client_rect_codec_calls() noexcept { return calls; }

} // namespace tests

namespace backend::android17::os::detail {

// Preserve the existing parser's WireError boundary for this test transport.
// The typed native leaf returns a status; no handwritten Rect decoder exists.
WireRect ParcelReader::rect() {
    if (!read_entry) fail("generated Rect fixture is not installed");
    javaless_codec_call call{parcel_};
    Rect value{};
    ++calls;
    const auto status = read_entry(&call, &value);
    if (status != JAVALESS_CODEC_OK) fail("generated Rect fixture status=" + std::to_string(status));
    return WireRect{value.f_nleft, value.f_ntop, value.f_nright, value.f_nbottom};
}

} // namespace backend::android17::os::detail
