#include "backend/android17/os/bootstrap/native/codec_compiler.hpp"

#include <backend/android17/os/codec.hpp>
#include <backend/ndk/os/parcel.hpp>

#include "tests/aidl_codegen/exercise_bindings.hpp"
#include "tests/aidl_codegen/exercise_bindings_llvm.hpp"
#include "tests/aidl_codegen/arrays_bindings.hpp"
#include "tests/aidl_codegen/arrays_bindings_llvm.hpp"

#include <binder/Parcel.h>
#include <binder/Status.h>
#include <utils/String16.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace native = backend::android17::os::detail;
namespace exercise = backend::android17::os::generated::nexercise;
namespace arrays = backend::android17::os::generated::narrays;
using backend::android17::os::CodecCall;
using backend::android17::os::CodecError;
using backend::android17::os::CodecLimits;
using backend::android17::os::CodecStatus;
using backend::ndk::os::Parcel;
using Packet = javaless_codec_v1_nexercise_njl_2efixture_2ePacket;
using Choice = javaless_codec_v1_nexercise_njl_2efixture_2ePayloadChoice;
using Item = javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_2eItem;

constexpr std::int32_t parcel_word = sizeof(std::int32_t);
constexpr std::int32_t union_number = javaless_codec_v1_nexercise_njl_2efixture_2ePayloadChoice_2eTag_nnumber;
constexpr std::int32_t union_text = javaless_codec_v1_nexercise_njl_2efixture_2ePayloadChoice_2eTag_ntext;
constexpr std::int32_t union_packet = javaless_codec_v1_nexercise_njl_2efixture_2ePayloadChoice_2eTag_npacket;
constexpr std::string_view unicode = "h\xc3\xa9\xf0\x9f\x8c\x8d";
constexpr std::u16string_view unicode16 = u"h\u00e9\U0001f30d";
constexpr std::array<std::int32_t, 3> sample_values{-19, 0, 77};
constexpr std::array<std::int8_t, 5> payload_values{-128, -1, 0, 1, 127};
int checks = 0;
int failures = 0;

void check(bool value, std::string_view message) noexcept {
    ++checks;
    if (!value) {
        ++failures;
        std::fprintf(stderr, "FAIL: %.*s\n", static_cast<int>(message.size()), message.data());
    }
}

void require(bool value, std::string_view message) noexcept {
    if (!value) {
        std::fprintf(stderr, "Fixture failure: %.*s\n", static_cast<int>(message.size()), message.data());
        std::terminate();
    }
}

struct LoadedCodecs {
    native::CodecArtifact artifact;
    core::owned<native::CodecFile> file;
    core::owned<native::CodecModule> module;
};

[[nodiscard]] LoadedCodecs compile(
    const native::CodecSchemaBinding& schema,
    std::span<const native::CodecRecordPlan> plans = {},
    std::span<const std::string_view> selected = {}) noexcept {
    auto artifact = native::compile_native_codecs(schema, plans, selected);
    if (!artifact) std::fprintf(stderr, "Compilation failed: %s type=%u: %s\n",
        artifact.error().operation.c_str(), artifact.error().type, artifact.error().message.c_str());
    require(bool(artifact), "LLVM and embedded LLD compilation");
    auto file = native::seal_codec_artifact(*artifact);
    if (!file) std::fprintf(stderr, "Sealing failed: %s\n", file.error().message.c_str());
    require(bool(file), "seal emitted native module");
    auto module = native::CodecModule::load(*artifact, file->get().descriptor(), schema.schema_id);
    if (!module) std::fprintf(stderr, "Loading failed: %s\n", module.error().message.c_str());
    require(bool(module), "load the exact sealed module and schema");
    return {std::move(*artifact), std::move(*file), std::move(*module)};
}

template<auto Declaration>
[[nodiscard]] decltype(Declaration) entry(native::CodecModule module, std::string_view symbol) noexcept {
    auto* address = module.entry(symbol);
    require(address != nullptr, "resolve exact generated operation symbol");
    return reinterpret_cast<decltype(Declaration)>(address);
}

[[nodiscard]] core::owned<Parcel> parcel() noexcept {
    auto result = Parcel::create();
    require(bool(result), "real AOSP-backed NDK Parcel");
    return std::move(*result);
}

[[nodiscard]] core::owned<Parcel> parcel(const android::Parcel& oracle) noexcept {
    auto result = parcel();
    require(AParcel_unmarshal(result.get().native_handle(), oracle.data(), oracle.dataSize()) == STATUS_OK,
            "import independent AOSP bytes");
    require(AParcel_setDataPosition(result.get().native_handle(), 0) == STATUS_OK, "rewind imported bytes");
    return result;
}

[[nodiscard]] core::owned<CodecCall> context(Parcel data, CodecLimits limits = {}) noexcept {
    auto result = CodecCall::create(data.native_handle(), limits);
    require(bool(result), "bounded runtime call context");
    return std::move(*result);
}

void rewind(Parcel data) noexcept {
    require(AParcel_setDataPosition(data.native_handle(), 0) == STATUS_OK, "rewind Parcel");
}

void check_bytes(Parcel data, const android::Parcel& oracle, std::string_view message) noexcept {
    const auto size = AParcel_getDataSize(data.native_handle());
    require(size >= 0, "native Parcel size");
    std::vector<std::uint8_t> result(static_cast<std::size_t>(size));
    if (size) require(AParcel_marshal(data.native_handle(), result.data(), 0, result.size()) == STATUS_OK,
                      "marshal object-free native Parcel");
    check(result.size() == oracle.dataSize() && std::equal(result.begin(), result.end(), oracle.data()), message);
}

[[nodiscard]] bool equal_string(javaless_codec_string value, std::string_view expected) noexcept {
    return value.size >= 0 && static_cast<std::size_t>(value.size) == expected.size() &&
        (expected.empty() || (value.data && std::string_view(value.data, value.size) == expected));
}

[[nodiscard]] Packet packet_value() noexcept {
    return {
        .f_ngeneration = 37,
        .f_ntimestamp = INT64_C(0x1020304050607080),
        .f_nenabled = 1,
        .f_nmagnitude = -3.5F,
        .f_nprecision = 11.25,
        .f_nlabel = {unicode.data(), static_cast<std::int32_t>(unicode.size())},
        .f_nsamples = {sample_values.data(), static_cast<std::int32_t>(sample_values.size())},
        .f_npayload = {payload_values.data(), static_cast<std::int32_t>(payload_values.size())},
        .f_nmode = javaless_codec_v1_nexercise_njl_2efixture_2eMode_nRUNNING,
    };
}

[[nodiscard]] bool equal_packet(const Packet& value) noexcept {
    const auto expected = packet_value();
    return value.f_ngeneration == expected.f_ngeneration && value.f_ntimestamp == expected.f_ntimestamp &&
        value.f_nenabled == expected.f_nenabled && value.f_nmagnitude == expected.f_nmagnitude &&
        value.f_nprecision == expected.f_nprecision && value.f_nmode == expected.f_nmode &&
        equal_string(value.f_nlabel, unicode) && value.f_nsamples.size == expected.f_nsamples.size &&
        value.f_npayload.size == expected.f_npayload.size && value.f_nsamples.data && value.f_npayload.data &&
        std::equal(sample_values.begin(), sample_values.end(), value.f_nsamples.data) &&
        std::equal(payload_values.begin(), payload_values.end(), value.f_npayload.data);
}

// Independent wire oracle: SDK 37 aidl --lang=java emits this field sequence
// for tests/aidl/fixtures/positive/jl/fixture/Packet.aidl. Actual scalar, Unicode,
// packed-array and alignment bytes come from the pinned AOSP Parcel library,
// not from generated schema metadata or the compiler's lowering helpers.
void write_packet_oracle(android::Parcel& oracle) noexcept {
    const auto start = oracle.dataPosition();
    const auto value = packet_value();
    require(oracle.writeInt32(0) == android::OK &&
        oracle.writeInt32(value.f_ngeneration) == android::OK &&
        oracle.writeInt64(value.f_ntimestamp) == android::OK &&
        oracle.writeBool(true) == android::OK && oracle.writeFloat(value.f_nmagnitude) == android::OK &&
        oracle.writeDouble(value.f_nprecision) == android::OK &&
        oracle.writeString16(unicode16.data(), unicode16.size()) == android::OK &&
        oracle.writeInt32Vector(std::vector<std::int32_t>(sample_values.begin(), sample_values.end())) == android::OK &&
        oracle.writeByteVector(std::vector<std::int8_t>(payload_values.begin(), payload_values.end())) == android::OK &&
        oracle.writeInt32(value.f_nmode) == android::OK, "AOSP Packet oracle fields");
    const auto end = oracle.dataPosition();
    oracle.setDataPosition(start);
    require(oracle.writeInt32(static_cast<std::int32_t>(end - start)) == android::OK, "AOSP sized Packet frame");
    oracle.setDataPosition(end);
}

[[nodiscard]] std::expected<Packet, CodecError> read_packet(native::CodecModule module, CodecCall call) noexcept {
    return exercise::njl_2efixture_2ePacket_read_value(
        entry<&javaless_codec_v1_nexercise_njl_2efixture_2ePacket_read_value>(module,
            "javaless_codec_v1_nexercise_njl_2efixture_2ePacket_read_value"), call);
}

[[nodiscard]] std::expected<void, CodecError> write_packet(native::CodecModule module, CodecCall call,
                                                         const Packet& value) noexcept {
    return exercise::njl_2efixture_2ePacket_write_value(
        entry<&javaless_codec_v1_nexercise_njl_2efixture_2ePacket_write_value>(module,
            "javaless_codec_v1_nexercise_njl_2efixture_2ePacket_write_value"), call, value);
}

[[nodiscard]] std::expected<Choice, CodecError> read_choice(native::CodecModule module, CodecCall call) noexcept {
    return exercise::njl_2efixture_2ePayloadChoice_read_value(
        entry<&javaless_codec_v1_nexercise_njl_2efixture_2ePayloadChoice_read_value>(module,
            "javaless_codec_v1_nexercise_njl_2efixture_2ePayloadChoice_read_value"), call);
}

[[nodiscard]] std::expected<void, CodecError> write_choice(native::CodecModule module, CodecCall call,
                                                         const Choice& value) noexcept {
    return exercise::njl_2efixture_2ePayloadChoice_write_value(
        entry<&javaless_codec_v1_nexercise_njl_2efixture_2ePayloadChoice_write_value>(module,
            "javaless_codec_v1_nexercise_njl_2efixture_2ePayloadChoice_write_value"), call, value);
}

[[nodiscard]] std::expected<Item, CodecError> read_item(native::CodecModule module, CodecCall call) noexcept {
    return arrays::ncodec_2efixture_2eIArrays_2eItem_read_value(
        entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_2eItem_read_value>(module,
            "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_2eItem_read_value"), call);
}

[[nodiscard]] Item item_value() noexcept {
    return {19, -0.75F, 3.25, 0x263a, {unicode.data(), static_cast<std::int32_t>(unicode.size())},
        javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_2eMode_nIDLE};
}

[[nodiscard]] bool equal_item(const Item& value) noexcept {
    const auto expected = item_value();
    return value.f_ncount == expected.f_ncount && value.f_nratio == expected.f_nratio &&
        value.f_nprecise == expected.f_nprecise && value.f_ncode == expected.f_ncode &&
        value.f_nmode == expected.f_nmode && equal_string(value.f_nlabel, unicode);
}

void write_item_oracle(android::Parcel& oracle, const Item& value) noexcept {
    const auto start = oracle.dataPosition();
    require(value.f_nlabel.size >= 0 && value.f_nlabel.data, "nonnull Item oracle string");
    const android::String16 label(value.f_nlabel.data, static_cast<std::size_t>(value.f_nlabel.size));
    require(oracle.writeInt32(0) == android::OK && oracle.writeInt32(value.f_ncount) == android::OK &&
        oracle.writeFloat(value.f_nratio) == android::OK && oracle.writeDouble(value.f_nprecise) == android::OK &&
        oracle.writeChar(value.f_ncode) == android::OK && oracle.writeString16(label) == android::OK &&
        oracle.writeInt32(value.f_nmode) == android::OK, "SDK Java Item field order with AOSP primitive operations");
    const auto end = oracle.dataPosition();
    oracle.setDataPosition(start);
    require(oracle.writeInt32(static_cast<std::int32_t>(end - start)) == android::OK, "Item sized frame");
    oracle.setDataPosition(end);
}

[[nodiscard]] std::array<javaless_codec_string, 3> names_value() noexcept {
    return {{{unicode.data(), static_cast<std::int32_t>(unicode.size())}, {nullptr, -1}, {nullptr, 0}}};
}

[[nodiscard]] bool equal_names(const javaless_codec_string* data, std::int32_t size) noexcept {
    return size == 3 && data && equal_string(data[0], unicode) && data[1].size == -1 &&
        data[1].data == nullptr && equal_string(data[2], "");
}

void write_names_oracle(android::Parcel& oracle) noexcept {
    const std::vector<std::optional<android::String16>> names{
        android::String16(unicode16.data(), unicode16.size()), std::nullopt, android::String16()};
    require(oracle.writeString16Vector(names) == android::OK, "AOSP nullable string sequence oracle");
}

void test_packet(native::CodecModule module) noexcept {
    auto data = parcel();
    auto call = context(data.get());
    const auto value = packet_value();
    check(bool(write_packet(module, call.get(), value)), "generated Packet writer succeeds");
    android::Parcel oracle;
    write_packet_oracle(oracle);
    check_bytes(data.get(), oracle, "sized Packet bytes match AOSP, including Unicode and packed signed bytes");
    rewind(data.get());
    const auto decoded = read_packet(module, call.get());
    check(decoded && equal_packet(*decoded), "generated Packet reader returns every typed value");
    check(AParcel_getDataPosition(data.get().native_handle()) == static_cast<std::int32_t>(oracle.dataSize()),
          "Packet reader consumes exactly its frame");

    auto independent = parcel(oracle);
    auto independent_call = context(independent.get());
    auto independent_value = read_packet(module, independent_call.get());
    check(independent_value && equal_packet(*independent_value), "generated reader accepts independently produced AOSP wire bytes");

    // AIDL fields added by a newer writer are skipped up to the declared frame,
    // while the next Parcel value remains untouched.
    require(oracle.writeInt64(INT64_C(0x123456789)) == android::OK, "unknown trailing field");
    const auto frame_end = oracle.dataPosition();
    oracle.setDataPosition(0);
    require(oracle.writeInt32(static_cast<std::int32_t>(frame_end)) == android::OK, "extend declared frame");
    oracle.setDataPosition(frame_end);
    constexpr std::int32_t next_value = 909;
    require(oracle.writeInt32(next_value) == android::OK, "following value");
    auto extended = parcel(oracle);
    auto extended_call = context(extended.get());
    auto extended_value = read_packet(module, extended_call.get());
    check(extended_value && equal_packet(*extended_value), "unknown trailing parcelable fields preserve known members");
    std::int32_t following = 0;
    check(AParcel_getDataPosition(extended.get().native_handle()) == static_cast<std::int32_t>(frame_end) &&
        AParcel_readInt32(extended.get().native_handle(), &following) == STATUS_OK && following == next_value,
        "forward-compatible frame skip leaves next top-level value intact");

    Packet nullable = value;
    nullable.f_nlabel = {nullptr, -1};
    nullable.f_nsamples = {nullptr, -1};
    nullable.f_npayload = {nullptr, 0};
    auto null_data = parcel();
    auto null_call = context(null_data.get());
    check(bool(write_packet(module, null_call.get(), nullable)), "nullable Packet members write without fabricated contents");
    rewind(null_data.get());
    const auto null_value = read_packet(module, null_call.get());
    check(null_value && null_value->f_nlabel.size == -1 && !null_value->f_nlabel.data &&
        null_value->f_nsamples.size == -1 && !null_value->f_nsamples.data && null_value->f_npayload.size == 0,
        "nullable and empty Packet members remain distinct");
}

void test_methods(native::CodecModule module) noexcept {
    auto data = parcel();
    auto call = context(data.get());
    const javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_request request{-19, 77};
    const auto write_request = entry<&javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_write_request>(
        module, "javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_write_request");
    const auto read_request = entry<&javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_read_request>(
        module, "javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_read_request");
    check(bool(exercise::njl_2efixture_2eIExercise_ncompare_write_request(write_request, call.get(), request)),
          "generated method request writer");
    android::Parcel oracle;
    require(oracle.writeInt32(request.f_nleft) == android::OK && oracle.writeInt32(request.f_nright) == android::OK,
            "AOSP request payload after transport-owned interface token");
    check_bytes(data.get(), oracle, "method request is the declared parameter payload");
    rewind(data.get());
    const auto decoded = exercise::njl_2efixture_2eIExercise_ncompare_read_request(read_request, call.get());
    check(decoded && decoded->f_nleft == request.f_nleft && decoded->f_nright == request.f_nright,
          "generated request reader uses exact typed parameter record");

    const auto write_reply = entry<&javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_write_reply>(
        module, "javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_write_reply");
    const auto read_reply = entry<&javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_read_reply>(
        module, "javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_read_reply");
    auto reply_data = parcel();
    auto reply_call = context(reply_data.get());
    const javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_reply reply{-42};
    check(bool(exercise::njl_2efixture_2eIExercise_ncompare_write_reply(write_reply, reply_call.get(), reply)),
          "generated reply writer emits successful Binder status");
    android::Parcel reply_oracle;
    require(android::binder::Status::ok().writeToParcel(&reply_oracle) == android::OK &&
        reply_oracle.writeInt32(reply.return_value) == android::OK, "AOSP Binder reply oracle");
    check_bytes(reply_data.get(), reply_oracle, "reply bytes include real Binder status before the return value");
    rewind(reply_data.get());
    const auto decoded_reply = exercise::njl_2efixture_2eIExercise_ncompare_read_reply(read_reply, reply_call.get());
    check(decoded_reply && decoded_reply->return_value == reply.return_value, "reply status and return value decode together");

    android::Parcel denied;
    require(android::binder::Status::fromExceptionCode(android::binder::Status::EX_SECURITY, "denied").writeToParcel(&denied)
            == android::OK, "AOSP remote exception");
    auto denied_data = parcel(denied);
    auto denied_call = context(denied_data.get());
    const auto denied_result = exercise::njl_2efixture_2eIExercise_ncompare_read_reply(read_reply, denied_call.get());
    check(!denied_result && denied_result.error().code == CodecStatus::remote_exception() &&
        denied_result.error().exception_code == android::binder::Status::EX_SECURITY &&
        denied_result.error().operation() == "jl.fixture.IExercise.compare:read_reply",
        "generated wrapper preserves exact remote exception and method identity");

    auto absent_data = parcel();
    auto absent_call = context(absent_data.get());
    const auto absent = exercise::njl_2efixture_2eIExercise_ncompare_read_request(nullptr, absent_call.get());
    check(!absent && absent.error().code == CodecStatus::invalid_abi(), "missing generated entry cannot report success");
}

void test_unions(native::CodecModule module) noexcept {
    for (const auto tag : {union_number, union_text, union_packet}) {
        Choice input{};
        input.tag = tag;
        android::Parcel oracle;
        require(oracle.writeInt32(tag) == android::OK, "AOSP union discriminant");
        if (tag == union_number) {
            input.value.f_nnumber = -314;
            require(oracle.writeInt32(input.value.f_nnumber) == android::OK, "AOSP number alternative");
        } else if (tag == union_text) {
            input.value.f_ntext = {unicode.data(), static_cast<std::int32_t>(unicode.size())};
            require(oracle.writeString16(unicode16.data(), unicode16.size()) == android::OK, "AOSP string alternative");
        } else {
            input.value.f_npacket = packet_value();
            require(oracle.writeInt32(1) == android::OK, "Java typed-object presence marker");
            write_packet_oracle(oracle);
        }
        auto data = parcel();
        auto call = context(data.get());
        check(bool(write_choice(module, call.get(), input)), "each supported generated union alternative writes");
        check_bytes(data.get(), oracle, "union bytes match Java tag/typed-object framing and genuine AOSP values");
        rewind(data.get());
        const auto value = read_choice(module, call.get());
        check(value && value->tag == tag &&
            ((tag == union_number && value->value.f_nnumber == input.value.f_nnumber) ||
             (tag == union_text && equal_string(value->value.f_ntext, unicode)) ||
             (tag == union_packet && equal_packet(value->value.f_npacket))), "generated union preserves active alternative");
    }
    constexpr std::int32_t unknown_tag = 99;
    android::Parcel oracle;
    require(oracle.writeInt32(unknown_tag) == android::OK, "unknown union tag fixture");
    auto data = parcel(oracle);
    auto call = context(data.get());
    const auto value = read_choice(module, call.get());
    check(!value && value.error().code == CodecStatus::invalid_value(), "unknown wire union tag is rejected");
    auto output = parcel();
    auto output_call = context(output.get());
    Choice invalid{};
    invalid.tag = unknown_tag;
    const auto written = write_choice(module, output_call.get(), invalid);
    check(!written && written.error().code == CodecStatus::invalid_value(), "unknown C union tag is rejected");
}

void test_packet_failures(native::CodecModule module) noexcept {
    android::Parcel empty;
    require(empty.writeInt32(parcel_word) == android::OK, "empty sized frame");
    auto empty_data = parcel(empty);
    auto empty_call = context(empty_data.get());
    const auto empty_value = read_packet(module, empty_call.get());
    check(empty_value && empty_value->f_ngeneration == 0 && empty_value->f_ntimestamp == 0 &&
        empty_value->f_nenabled == 0 && empty_value->f_nmagnitude == 0 && empty_value->f_nprecision == 0 &&
        empty_value->f_nmode == javaless_codec_v1_nexercise_njl_2efixture_2eMode_nIDLE &&
        empty_value->f_nlabel.size == -1 && empty_value->f_nsamples.size == -1 && empty_value->f_npayload.size == -1,
        "short versioned frame returns declared defaults, including nullable views");
    for (const auto size : {-1, 0, parcel_word - 1, parcel_word + 2, std::numeric_limits<std::int32_t>::max()}) {
        android::Parcel malformed;
        require(malformed.writeInt32(size) == android::OK && malformed.writeInt32(123) == android::OK,
                "malformed frame fixture");
        auto data = parcel(malformed);
        auto call = context(data.get());
        const auto result = read_packet(module, call.get());
        check(!result && result.error().code == CodecStatus::invalid_value(),
              "negative, undersized, partial-field and oversized frames are rejected");
    }
    android::Parcel valid;
    write_packet_oracle(valid);
    struct BudgetCase {
        CodecLimits limits;
        bool ndk_allocation_limit;
    };
    constexpr std::array budgets{
        BudgetCase{CodecLimits{.max_depth = 1}, false},
        BudgetCase{CodecLimits{.max_depth = 2, .max_steps = 2}, false},
        BudgetCase{CodecLimits{.max_array_elements = 2}, true},
        BudgetCase{CodecLimits{.max_string_bytes = 2}, true},
    };
    for (const auto& budget : budgets) {
        auto data = parcel(valid);
        auto call = context(data.get(), budget.limits);
        const auto result = read_packet(module, call.get());
        const auto expected = budget.ndk_allocation_limit ? CodecStatus::parcel_error() : CodecStatus::limit_exceeded();
        check(!result && result.error().code == expected,
              "native generated control flow enforces depth, step, count and string budgets");
        if (budget.ndk_allocation_limit) check(!result && result.error().parcel_error &&
            result.error().parcel_error->code == core::semantic::ParcelErrorCode::allocation_limit(),
            "bounded NDK reads retain the backend's exact allocation-limit error");
        check(javaless_codec_v1_status(call.get().native_handle()) == expected.diagnostic_code(),
              "generated failure remains sticky in the call context");
    }
    auto data = parcel();
    auto call = context(data.get());
    auto invalid = packet_value();
    invalid.f_nenabled = 2;
    const auto result = write_packet(module, call.get(), invalid);
    check(!result && result.error().code == CodecStatus::invalid_value(), "noncanonical Boolean cannot cross the generated C ABI");
}

void test_optional_methods(native::CodecModule module) noexcept {
    const auto write_request = entry<&javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ndescribe_write_request>(
        module, "javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ndescribe_write_request");
    const auto read_request = entry<&javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ndescribe_read_request>(
        module, "javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ndescribe_read_request");
    const auto packet = packet_value();
    for (const bool present : {false, true}) {
        auto data = parcel();
        auto call = context(data.get());
        const javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ndescribe_request input{present ? &packet : nullptr};
        check(bool(exercise::njl_2efixture_2eIExercise_ndescribe_write_request(write_request, call.get(), input)),
            "optional record method parameter writes present and absent cases");
        android::Parcel oracle;
        require(oracle.writeInt32(present ? 1 : 0) == android::OK, "Java nullable typed-object marker");
        if (present) write_packet_oracle(oracle);
        check_bytes(data.get(), oracle, "optional record wire matches Java typed-object presence framing");
        rewind(data.get());
        const auto result = exercise::njl_2efixture_2eIExercise_ndescribe_read_request(read_request, call.get());
        check(result && (present ? result->f_nrequest && equal_packet(*result->f_nrequest) : !result->f_nrequest),
            "optional record C pointer preserves Java nullability");
    }
    const auto write_reply = entry<&javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ndescribe_write_reply>(
        module, "javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ndescribe_write_reply");
    const auto read_reply = entry<&javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ndescribe_read_reply>(
        module, "javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ndescribe_read_reply");
    for (const auto text : names_value()) {
        auto data = parcel();
        auto call = context(data.get());
        const javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ndescribe_reply input{text};
        check(bool(exercise::njl_2efixture_2eIExercise_ndescribe_write_reply(write_reply, call.get(), input)),
            "nullable string method return writes");
        rewind(data.get());
        const auto result = exercise::njl_2efixture_2eIExercise_ndescribe_read_reply(read_reply, call.get());
        check(result && (text.size == -1 ? result->return_value.size == -1 && !result->return_value.data :
            equal_string(result->return_value, std::string_view(text.data ? text.data : "", text.size))),
            "method return distinguishes Unicode, null, and empty");
    }
}

void test_item_defaults(native::CodecModule module) noexcept {
    // SDK 37's generated Java Item constructs these defaults before consuming
    // the versioned frame. The test deliberately supplies only earlier fields.
    for (const std::int32_t frame_size : {parcel_word, 2 * parcel_word, 5 * parcel_word}) {
        android::Parcel oracle;
        require(oracle.writeInt32(frame_size) == android::OK, "short Item frame");
        if (frame_size >= 2 * parcel_word) require(oracle.writeInt32(81) == android::OK, "provided Item count");
        if (frame_size >= 5 * parcel_word) require(oracle.writeFloat(-4.25F) == android::OK &&
            oracle.writeDouble(8.5) == android::OK, "provided Item floating fields");
        auto data = parcel(oracle);
        auto call = context(data.get());
        const auto value = read_item(module, call.get());
        check(value && value->f_ncount == (frame_size >= 2 * parcel_word ? 81 : 7) &&
            value->f_nratio == (frame_size >= 5 * parcel_word ? -4.25F : 2.5F) &&
            value->f_nprecise == (frame_size >= 5 * parcel_word ? 8.5 : -1.5) &&
            value->f_ncode == 'x' && equal_string(value->f_nlabel, "hello world") &&
            value->f_nmode == javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_2eMode_nRUNNING,
            "short sized Item retains declared integer, float, double, char, string and enum defaults");
        check(AParcel_getDataPosition(data.get().native_handle()) == frame_size,
            "short Item consumes exactly the available versioned fields");
    }
    auto data = parcel();
    auto call = context(data.get());
    const auto input = item_value();
    const auto write = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_2eItem_write_value>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_2eItem_write_value");
    check(bool(arrays::ncodec_2efixture_2eIArrays_2eItem_write_value(write, call.get(), input)), "write all Item members");
    android::Parcel oracle;
    write_item_oracle(oracle, input);
    check_bytes(data.get(), oracle, "Item wire matches generated Java order and genuine AOSP Unicode conversion");
    rewind(data.get());
    const auto value = read_item(module, call.get());
    check(value && equal_item(*value), "present Item values overwrite every declared default");

    android::Parcel short_frame;
    require(short_frame.writeInt32(parcel_word) == android::OK, "default string budget fixture");
    auto short_data = parcel(short_frame);
    CodecLimits limits;
    limits.max_string_bytes = std::string_view("hello world").size() - 1;
    auto limited_call = context(short_data.get(), limits);
    const auto limited = read_item(module, limited_call.get());
    check(!limited && limited.error().code == CodecStatus::limit_exceeded(),
        "absent declared string default obeys the same byte budget as decoded values");
}

void test_output_arrays(native::CodecModule module) noexcept {
    const auto write_request = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_write_request>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_write_request");
    const auto read_request = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_read_request>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_read_request");
    const auto names = names_value();
    const javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_request request{3, {names.data(), 3}};
    auto data = parcel();
    auto call = context(data.get());
    check(bool(arrays::ncodec_2efixture_2eIArrays_nfill_write_request(write_request, call.get(), request)),
        "out-array request writes requested length plus inout payload");
    android::Parcel oracle;
    require(oracle.writeInt32(3) == android::OK, "Java proxy samples.length");
    write_names_oracle(oracle);
    check_bytes(data.get(), oracle, "fixed out array contributes no request bytes; string null elements remain intact");
    rewind(data.get());
    const auto decoded = arrays::ncodec_2efixture_2eIArrays_nfill_read_request(read_request, call.get());
    check(decoded && decoded->f_nsamples_24requested_5flength == 3 &&
        equal_names(decoded->f_nnames.data, decoded->f_nnames.size), "out-array request and nullable names decode");

    for (const auto requested : {-1, -2}) {
        android::Parcel negative;
        require(negative.writeInt32(requested) == android::OK && negative.writeInt32(-1) == android::OK,
            "negative output length and null inout names");
        auto input = parcel(negative);
        auto input_call = context(input.get());
        const auto result = arrays::ncodec_2efixture_2eIArrays_nfill_read_request(read_request, input_call.get());
        check(requested == -1 ? result && result->f_nsamples_24requested_5flength == -1 && result->f_nnames.size == -1 :
            !result && result.error().code == CodecStatus::invalid_value(),
            "nullable out length accepts canonical Java null and rejects malformed negatives");
        auto output = parcel();
        auto output_call = context(output.get());
        const javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_request invalid{requested, {nullptr, -1}};
        const auto written = arrays::ncodec_2efixture_2eIArrays_nfill_write_request(write_request, output_call.get(), invalid);
        check(!written && written.error().code == CodecStatus::invalid_value(),
            "out-array proxy writer requires a real nonnegative requested length");
    }

    const auto write_reply = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_write_reply>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_write_reply");
    const auto read_reply = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_read_reply>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_read_reply");
    const javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nfill_reply reply{
        {sample_values.data(), static_cast<std::int32_t>(sample_values.size())}, {{17, -21}}, {names.data(), 3}};
    auto reply_data = parcel();
    auto reply_call = context(reply_data.get());
    check(bool(arrays::ncodec_2efixture_2eIArrays_nfill_write_reply(write_reply, reply_call.get(), reply)),
        "out and inout arrays write reply payload");
    android::Parcel reply_oracle;
    require(android::binder::Status::ok().writeToParcel(&reply_oracle) == android::OK &&
        reply_oracle.writeInt32Vector(std::vector<std::int32_t>(sample_values.begin(), sample_values.end())) == android::OK &&
        reply_oracle.writeInt32Vector(std::vector<std::int32_t>{17, -21}) == android::OK, "AOSP array reply oracle");
    write_names_oracle(reply_oracle);
    check_bytes(reply_data.get(), reply_oracle, "array reply includes Binder status and exact dynamic/fixed/string framing");
    rewind(reply_data.get());
    const auto result = arrays::ncodec_2efixture_2eIArrays_nfill_read_reply(read_reply, reply_call.get());
    check(result && result->f_nsamples.size == 3 && result->f_nsamples.data &&
        std::equal(sample_values.begin(), sample_values.end(), result->f_nsamples.data) &&
        result->f_nfixed.data[0] == 17 && result->f_nfixed.data[1] == -21 &&
        equal_names(result->f_nnames.data, result->f_nnames.size), "all output array values decode without losing shape");
}

void test_string_and_typed_lists(native::CodecModule module) noexcept {
    const auto strings_write = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nstrings_write_request>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nstrings_write_request");
    const auto strings_read = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nstrings_read_request>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nstrings_read_request");
    const auto names = names_value();
    const javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nstrings_request request{{names.data(), 3}};
    auto data = parcel();
    auto call = context(data.get());
    check(bool(arrays::ncodec_2efixture_2eIArrays_nstrings_write_request(strings_write, call.get(), request)),
        "Java StringList accepts null elements inside a nonnull list");
    android::Parcel oracle;
    write_names_oracle(oracle);
    check_bytes(data.get(), oracle, "StringList uses count and direct UTF16 strings without generic value tags");
    rewind(data.get());
    const auto decoded = arrays::ncodec_2efixture_2eIArrays_nstrings_read_request(strings_read, call.get());
    check(decoded && equal_names(decoded->f_nvalues.data, decoded->f_nvalues.size), "StringList preserves nullable elements");
    auto null_data = parcel();
    auto null_call = context(null_data.get());
    const javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nstrings_request null_list{{nullptr, -1}};
    const auto invalid = arrays::ncodec_2efixture_2eIArrays_nstrings_write_request(strings_write, null_call.get(), null_list);
    check(!invalid && invalid.error().code == CodecStatus::invalid_value(), "nonnull list rejects null container");

    const auto items_write = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nitems_write_request>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nitems_write_request");
    const auto items_read = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nitems_read_request>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nitems_read_request");
    const std::array<Item, 2> items{item_value(), item_value()};
    const javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nitems_request typed{{items.data(), 2}};
    auto typed_data = parcel();
    auto typed_call = context(typed_data.get());
    check(bool(arrays::ncodec_2efixture_2eIArrays_nitems_write_request(items_write, typed_call.get(), typed)),
        "typed parcelable list writes");
    android::Parcel typed_oracle;
    require(typed_oracle.writeInt32(2) == android::OK, "Java typed-list count");
    for (const auto& value : items) {
        require(typed_oracle.writeInt32(1) == android::OK, "Java typed-list element presence");
        write_item_oracle(typed_oracle, value);
    }
    check_bytes(typed_data.get(), typed_oracle, "typed list emits each Java presence marker and sized Item frame");
    rewind(typed_data.get());
    const auto values = arrays::ncodec_2efixture_2eIArrays_nitems_read_request(items_read, typed_call.get());
    check(values && values->f_nvalues.size == 2 && values->f_nvalues.data &&
        equal_item(values->f_nvalues.data[0]) && equal_item(values->f_nvalues.data[1]), "typed list returns bounded owned records");
    android::Parcel null_element;
    require(null_element.writeInt32(1) == android::OK && null_element.writeInt32(0) == android::OK,
        "null Java typed-list element fixture");
    auto null_element_data = parcel(null_element);
    auto null_element_call = context(null_element_data.get());
    const auto rejected = arrays::ncodec_2efixture_2eIArrays_nitems_read_request(items_read, null_element_call.get());
    check(!rejected && rejected.error().code == CodecStatus::invalid_value(),
        "by-value record ABI explicitly rejects an unrepresentable null typed-list element");
}

void test_fixed_matrix(native::CodecModule module) noexcept {
    const auto write = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nmatrix_write_request>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nmatrix_write_request");
    const auto read = entry<&javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nmatrix_read_request>(
        module, "javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nmatrix_read_request");
    const javaless_codec_v1_narrays_ncodec_2efixture_2eIArrays_nmatrix_request input{{{{{1, -2, 3}}, {{-4, 5, -6}}}}};
    auto data = parcel();
    auto call = context(data.get());
    check(bool(arrays::ncodec_2efixture_2eIArrays_nmatrix_write_request(write, call.get(), input)), "write nested fixed arrays");
    android::Parcel oracle;
    require(oracle.writeInt32(2) == android::OK && oracle.writeInt32Vector(std::vector<std::int32_t>{1, -2, 3}) == android::OK &&
        oracle.writeInt32Vector(std::vector<std::int32_t>{-4, 5, -6}) == android::OK, "AOSP nested fixed-array shape");
    check_bytes(data.get(), oracle, "nested fixed arrays retain Java length prefix at every dimension");
    rewind(data.get());
    const auto value = arrays::ncodec_2efixture_2eIArrays_nmatrix_read_request(read, call.get());
    check(value && value->f_nvalues.data[0].data[0] == 1 && value->f_nvalues.data[0].data[1] == -2 &&
        value->f_nvalues.data[0].data[2] == 3 && value->f_nvalues.data[1].data[0] == -4 &&
        value->f_nvalues.data[1].data[1] == 5 && value->f_nvalues.data[1].data[2] == -6,
        "fixed-array ABI stores every row and column in order");
    for (const bool outer : {true, false}) {
        android::Parcel malformed;
        require(malformed.writeInt32(outer ? 3 : 2) == android::OK, "matrix outer dimension");
        if (!outer) require(malformed.writeInt32Vector(std::vector<std::int32_t>{1, 2, 3, 4}) == android::OK,
            "complete matrix row with wrong inner dimension");
        auto bad_data = parcel(malformed);
        auto bad_call = context(bad_data.get());
        const auto result = arrays::ncodec_2efixture_2eIArrays_nmatrix_read_request(read, bad_call.get());
        check(!result && result.error().code == CodecStatus::invalid_value(), "fixed-array shape mismatch rejected before copying into the C array");
    }
}

// These are explicitly synthetic owned compiler plans, not captured framework
// DEX evidence. They isolate native lowering from the independently tested DEX
// binder. Actual wire bytes below come from AOSP Parcel with deliberately
// different reader/writer orders, never from iterating the plan under test.
struct Projected {
    std::int32_t right;
    std::int32_t left;
    javaless_codec_string text;
    javaless_codec_i64_array values;
};

constexpr std::uint32_t projection_integer = 0;
constexpr std::uint32_t projection_string = 1;
constexpr std::uint32_t projection_long = 2;
constexpr std::uint32_t projection_array = 3;
constexpr std::uint32_t projection_record = 4;
constexpr std::uint32_t projection_raw_fd = 5;
constexpr std::string_view projection_owner = "Lcodec/native/Projected;";
constexpr std::string_view projection_reader = "javaless_codec_v1_test_projection_read";
constexpr std::string_view projection_writer = "javaless_codec_v1_test_projection_write";
constexpr std::string_view projection_fd_reader = "javaless_codec_v1_test_raw_fd_read";
constexpr std::array projection_fields{
    native::CodecFieldBinding{"right", "I", projection_integer, 0, 0, offsetof(Projected, right)},
    native::CodecFieldBinding{"left", "I", projection_integer, 1, 1, offsetof(Projected, left)},
    native::CodecFieldBinding{"text", "Ljava/lang/String;", projection_string, 2, 2, offsetof(Projected, text)},
    native::CodecFieldBinding{"values", "[J", projection_array, 3, 3, offsetof(Projected, values)},
};
constexpr std::array projection_types{
    native::CodecTypeBinding{.canonical_name = "int", .java_descriptor = "I", .kind = native::CodecTypeKind::integer,
        .fields = {}, .size = sizeof(std::int32_t), .alignment = alignof(std::int32_t)},
    native::CodecTypeBinding{.canonical_name = "String", .java_descriptor = "Ljava/lang/String;", .kind = native::CodecTypeKind::string,
        .fields = {}, .size = sizeof(javaless_codec_string), .alignment = alignof(javaless_codec_string)},
    native::CodecTypeBinding{.canonical_name = "long", .java_descriptor = "J", .kind = native::CodecTypeKind::long_integer,
        .fields = {}, .size = sizeof(std::int64_t), .alignment = alignof(std::int64_t)},
    native::CodecTypeBinding{.canonical_name = "long[]", .java_descriptor = "[J", .kind = native::CodecTypeKind::dynamic_array,
        .element_type = projection_long, .fields = {}, .size = sizeof(javaless_codec_i64_array), .alignment = alignof(javaless_codec_i64_array),
        .sequence_encoding = native::CodecSequenceEncoding::array},
    native::CodecTypeBinding{.canonical_name = "codec.native.Projected", .java_descriptor = projection_owner,
        .kind = native::CodecTypeKind::record, .fields = projection_fields, .size = sizeof(Projected), .alignment = alignof(Projected)},
    native::CodecTypeBinding{.canonical_name = "java.io.FileDescriptor", .java_descriptor = "Ljava/io/FileDescriptor;",
        .kind = native::CodecTypeKind::file_descriptor, .fields = {}, .size = sizeof(std::int32_t), .alignment = alignof(std::int32_t)},
};
constexpr std::array projection_operations{
    native::CodecOperationBinding{.symbol = projection_reader, .declaration = "codec.native.Projected",
        .method = {}, .java_descriptor = {}, .role = native::CodecOperationRole::read_value, .type = projection_record},
    native::CodecOperationBinding{.symbol = projection_writer, .declaration = "codec.native.Projected",
        .method = {}, .java_descriptor = {}, .role = native::CodecOperationRole::write_value, .type = projection_record},
    native::CodecOperationBinding{.symbol = projection_fd_reader, .declaration = "java.io.FileDescriptor",
        .method = {}, .java_descriptor = {}, .role = native::CodecOperationRole::read_value, .type = projection_raw_fd},
};
constexpr native::CodecSchemaBinding projection_schema{
    native::codec_abi_version, "0000000000000000000000000000000000000000000000000000000000000001",
    "synthetic", "native-lowering-test-v1", projection_types, projection_operations};
constexpr std::array projection_selection{projection_reader, projection_writer};
constexpr std::array<std::int64_t, 3> projection_values{-9, std::numeric_limits<std::int64_t>::max(), 71};
constexpr std::int32_t vendor_default = 37;
constexpr std::int8_t vendor_byte = -12;

[[nodiscard]] native::CodecRecordPlan projection_plan(bool read) noexcept {
    native::CodecRecordPlan plan;
    plan.schema_id = projection_schema.schema_id;
    plan.type = projection_record;
    plan.role = read ? native::CodecOperationRole::read_value : native::CodecOperationRole::write_value;
    plan.method = {std::string(projection_owner), read ? "readFromParcel" : "writeToParcel",
        read ? "(Landroid/os/Parcel;)V" : "(Landroid/os/Parcel;I)V"};
    plan.source_methods.push_back(plan.method);
    plan.source_identities.emplace_back("synthetic-native-test#dex-sha1=0000000000000000000000000000000000000000");
    const auto field = [&](std::uint32_t member, native::CodecWireEncoding encoding) noexcept {
        const auto& semantic = projection_fields[member];
        native::CodecWireStep step;
        step.encoding = encoding;
        step.member_index = member;
        step.type = semantic.type;
        step.field = {std::string(projection_owner), std::string(semantic.name), std::string(semantic.java_descriptor), false};
        return step;
    };
    native::CodecWireStep extra;
    extra.encoding = native::CodecWireEncoding::int32;
    if (read) {
        plan.steps = {field(2, native::CodecWireEncoding::string8), field(1, native::CodecWireEncoding::int32),
            extra, field(3, native::CodecWireEncoding::int64_array), field(0, native::CodecWireEncoding::int32)};
    } else {
        extra.literal_bits = vendor_default;
        native::CodecWireStep byte;
        byte.encoding = native::CodecWireEncoding::byte;
        byte.literal_bits = static_cast<std::uint32_t>(static_cast<std::int32_t>(vendor_byte));
        native::CodecWireStep null;
        null.encoding = native::CodecWireEncoding::string16;
        null.literal_bits = 0;
        plan.steps = {field(0, native::CodecWireEncoding::int32), field(3, native::CodecWireEncoding::int64_array),
            extra, field(1, native::CodecWireEncoding::int32), field(2, native::CodecWireEncoding::string8), byte, null};
    }
    constexpr std::uint32_t instruction_stride = 6;
    for (std::size_t index = 0; index < plan.steps.size(); ++index)
        plan.steps[index].dex_pc = static_cast<std::uint32_t>(index + 1) * instruction_stride;
    return plan;
}

void test_bound_projection() noexcept {
    const std::array plans{projection_plan(true), projection_plan(false)};
    const auto unavailable = native::compile_native_codecs(projection_schema, plans);
    check(!unavailable && unavailable.error().code == native::CodecCompileErrorCode::unavailable_codec() &&
        unavailable.error().type == projection_raw_fd, "unsupported raw FileDescriptor has an explicit compile failure");
    auto code = compile(projection_schema, plans, projection_selection);
    check(code.module.get().size() == projection_selection.size() && code.module.get().entry(projection_fd_reader) == nullptr,
        "selected native operations exclude an unrelated unsupported operation");
    using Reader = javaless_codec_status (*)(javaless_codec_call*, Projected*) noexcept;
    using Writer = javaless_codec_status (*)(javaless_codec_call*, const Projected*) noexcept;
    const auto read = reinterpret_cast<Reader>(code.module.get().entry(projection_reader));
    const auto write = reinterpret_cast<Writer>(code.module.get().entry(projection_writer));
    require(read && write, "resolve synthetic native projection entries");
    const Projected expected{73, -21, {unicode.data(), static_cast<std::int32_t>(unicode.size())},
        {projection_values.data(), static_cast<std::int32_t>(projection_values.size())}};

    android::Parcel input_oracle;
    require(input_oracle.writeString8(unicode.data(), unicode.size()) == android::OK &&
        input_oracle.writeInt32(expected.left) == android::OK && input_oracle.writeInt32(991) == android::OK &&
        input_oracle.writeInt64Vector(std::vector<std::int64_t>(projection_values.begin(), projection_values.end())) == android::OK &&
        input_oracle.writeInt32(expected.right) == android::OK, "independent reordered reader oracle with discarded vendor field");
    auto input = parcel(input_oracle);
    auto input_call = context(input.get());
    Projected decoded{};
    check(read(input_call.get().native_handle(), &decoded) == JAVALESS_CODEC_OK && decoded.right == expected.right &&
        decoded.left == expected.left && equal_string(decoded.text, unicode) && decoded.values.size == 3 && decoded.values.data &&
        std::equal(projection_values.begin(), projection_values.end(), decoded.values.data),
        "native DEX plan maps reordered String8, scalar and int64-array reads into exact C members");
    check(AParcel_getDataPosition(input.get().native_handle()) == static_cast<std::int32_t>(input_oracle.dataSize()),
        "discarded DEX field still consumes its exact wire payload");

    auto output = parcel();
    auto output_call = context(output.get());
    check(write(output_call.get().native_handle(), &expected) == JAVALESS_CODEC_OK, "independently bound writer emits native code");
    android::Parcel output_oracle;
    require(output_oracle.writeInt32(expected.right) == android::OK &&
        output_oracle.writeInt64Vector(std::vector<std::int64_t>(projection_values.begin(), projection_values.end())) == android::OK &&
        output_oracle.writeInt32(vendor_default) == android::OK && output_oracle.writeInt32(expected.left) == android::OK &&
        output_oracle.writeString8(unicode.data(), unicode.size()) == android::OK && output_oracle.writeByte(vendor_byte) == android::OK &&
        output_oracle.writeString16(nullptr, 0) == android::OK, "independent writer oracle with proved vendor defaults");
    check_bytes(output.get(), output_oracle, "writer uses its own DEX order, String8 framing and proved integer/byte/null literals");

    for (const bool string : {true, false}) {
        auto data = parcel();
        auto call = context(data.get());
        auto invalid = expected;
        if (string) invalid.text = {nullptr, -1};
        else invalid.values = {nullptr, -1};
        check(write(call.get().native_handle(), &invalid) == JAVALESS_CODEC_INVALID_VALUE,
            "DEX-bound writer enforces nonnullable string and primitive-array views");
        android::Parcel null_oracle;
        if (string) require(null_oracle.writeString8(nullptr, 0) == android::OK, "null String8 fixture");
        else require(null_oracle.writeString8(unicode.data(), unicode.size()) == android::OK &&
            null_oracle.writeInt32(expected.left) == android::OK && null_oracle.writeInt32(991) == android::OK &&
            null_oracle.writeInt32(-1) == android::OK, "null int64-array fixture");
        auto null_data = parcel(null_oracle);
        auto null_call = context(null_data.get());
        check(read(null_call.get().native_handle(), &decoded) == JAVALESS_CODEC_INVALID_VALUE,
            "DEX-bound reader rejects null for a nonnullable C view");
    }

    const auto rejected = [&](std::size_t index, auto mutate, std::string_view message) noexcept {
        auto invalid = plans;
        mutate(invalid[index]);
        const auto result = native::compile_native_codecs(projection_schema, invalid, projection_selection);
        check(!result && result.error().code == native::CodecCompileErrorCode::invalid_schema(), message);
    };
    rejected(0, [](auto& plan) noexcept { plan.steps[0].encoding = static_cast<native::CodecWireEncoding>(999); },
        "unknown wire encoding is rejected before LLVM type construction");
    rejected(0, [](auto& plan) noexcept { plan.steps[3].encoding = native::CodecWireEncoding::int32_array; },
        "int32 array encoding cannot bind an int64 array member");
    rejected(0, [](auto& plan) noexcept { plan.steps[1].field.owner = "Lother/Owner;"; },
        "DEX field owner must be the exact projected Java record");
    rejected(0, [](auto& plan) noexcept { plan.steps[1].field.is_static = true; },
        "static field cannot masquerade as instance Parcel dataflow");
    rejected(0, [](auto& plan) noexcept { plan.steps.pop_back(); }, "missing semantic field fails compilation");
    rejected(0, [](auto& plan) noexcept { auto step = plan.steps.back(); step.dex_pc += 6; plan.steps.push_back(step); },
        "duplicate semantic field fails compilation");
    rejected(0, [](auto& plan) noexcept { plan.steps[1].dex_pc = plan.steps[0].dex_pc; },
        "nonmonotonic DEX source positions cannot reorder instructions silently");
    rejected(0, [](auto& plan) noexcept { plan.source_identities[0] = "unhashed-input"; },
        "missing DEX hash provenance fails compilation");
    rejected(0, [](auto& plan) noexcept { plan.source_methods[0].name = "anotherReader"; },
        "root method must match its retained source identity");
    rejected(0, [](auto& plan) noexcept { plan.schema_id[0] = 'f'; }, "foreign schema plan cannot enter native lowering");
    rejected(1, [](auto& plan) noexcept { plan.steps[2].literal_bits.reset(); },
        "unbound vendor write requires a proved literal");
    rejected(1, [](auto& plan) noexcept { plan.steps.back().literal_bits = 1; },
        "reference literal cannot invent a nonnull native address");
    rejected(1, [](auto& plan) noexcept { plan.steps[5].literal_bits = 128; },
        "byte literal must have canonical Java signed-register bits");
    const std::array unknown{std::string_view("javaless_codec_v1_absent_operation")};
    const auto unknown_result = native::compile_native_codecs(projection_schema, plans, unknown);
    check(!unknown_result && unknown_result.error().code == native::CodecCompileErrorCode::invalid_schema(),
        "unknown requested operation is not silently omitted");
    const std::array duplicate{projection_reader, projection_reader};
    const auto duplicate_result = native::compile_native_codecs(projection_schema, plans, duplicate);
    check(!duplicate_result && duplicate_result.error().code == native::CodecCompileErrorCode::invalid_schema(),
        "duplicate requested operation is rejected");
}

} // namespace

int main() noexcept {
    auto exercise_code = compile(exercise::schema);
    check(exercise_code.module.get().size() == exercise::operation_symbols.size(), "all generated exercise operations are emitted and resolved");
    test_packet(exercise_code.module.get());
    test_methods(exercise_code.module.get());
    test_unions(exercise_code.module.get());
    test_packet_failures(exercise_code.module.get());
    test_optional_methods(exercise_code.module.get());
    auto arrays_code = compile(arrays::schema);
    check(arrays_code.module.get().size() == arrays::operation_symbols.size(), "all generated array operations are emitted and resolved");
    test_item_defaults(arrays_code.module.get());
    test_output_arrays(arrays_code.module.get());
    test_string_and_typed_lists(arrays_code.module.get());
    test_fixed_matrix(arrays_code.module.get());
    test_bound_projection();
    std::printf("native codec compiler: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
