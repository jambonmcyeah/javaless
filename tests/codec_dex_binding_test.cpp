#include "backend/common/os/bootstrap/parcel/codec_dex_binding.hpp"
#include "backend/android17/os/bootstrap/parcel/codec_dex_target.hpp"

#include <dex/dex_instruction-inl.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
namespace codec = backend::common::os::detail;
using NativeTarget = backend::android17::os::detail::CodecDexTarget;
using Instruction = art::Instruction;
inline constexpr std::uint16_t register_byte_shift = 8;
inline constexpr std::uint16_t register_nibble_shift = 4;
inline constexpr std::uint16_t high_nibble_shift = 12;
int checks = 0;
int failures = 0;

void check(bool condition, std::string_view message) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %.*s\n", static_cast<int>(message.size()), message.data());
    }
}

struct Assembly {
    std::vector<std::uint16_t> words;
    void one(Instruction::Code opcode, std::uint16_t reg = 0) noexcept {
        words.push_back(static_cast<std::uint16_t>(opcode) | (reg << register_byte_shift));
    }
    void field(Instruction::Code opcode, std::uint16_t value, std::uint16_t object, std::uint16_t index) noexcept {
        words.push_back(static_cast<std::uint16_t>(opcode) | (value << register_byte_shift) | (object << high_nibble_shift));
        words.push_back(index);
    }
    void invoke(std::uint16_t method, std::initializer_list<std::uint16_t> registers,
                Instruction::Code opcode = Instruction::INVOKE_VIRTUAL) noexcept {
        const auto values = std::span(registers.begin(), registers.size());
        std::uint16_t packed = 0;
        for (std::size_t index = 0; index < values.size() && index < 4; ++index)
            packed |= values[index] << (register_nibble_shift * index);
        const std::uint16_t fifth = values.size() == 5 ? values[4] : 0;
        words.push_back(static_cast<std::uint16_t>(opcode) |
                        (static_cast<std::uint16_t>(values.size()) << high_nibble_shift) |
                        (fifth << register_byte_shift));
        words.push_back(method);
        words.push_back(packed);
    }
    void invoke_range(std::uint16_t method, std::uint16_t first, std::uint16_t count) noexcept {
        words.push_back(static_cast<std::uint16_t>(Instruction::INVOKE_VIRTUAL_RANGE) | (count << register_byte_shift));
        words.push_back(method); words.push_back(first);
    }
    void literal(std::uint16_t target, std::int16_t value) noexcept {
        one(Instruction::CONST_16, target);
        words.push_back(static_cast<std::uint16_t>(value));
    }
    [[nodiscard]] std::vector<std::uint8_t> bytes() const noexcept {
        std::vector<std::uint8_t> result;
        for (const auto word : words) {
            result.push_back(static_cast<std::uint8_t>(word));
            result.push_back(static_cast<std::uint8_t>(word >> register_byte_shift));
        }
        return result;
    }
};

struct Fixture {
    inline static constexpr std::string_view owner = "Landroid/graphics/Rect;";
    std::array<codec::CodecFieldBinding, 4> fields{{
        {"bottom", "I", 0, 0, 0, 0}, {"left", "I", 0, 1, 1, 4},
        {"right", "I", 0, 2, 2, 8}, {"top", "I", 0, 3, 3, 12},
    }};
    std::array<codec::CodecTypeBinding, 2> types{};
    codec::CodecSchemaBinding schema;
    std::vector<codec::SnapshotField> field_refs;
    std::vector<codec::SnapshotMethod> method_refs;
    codec::ReaderMethod reader;
    codec::ReaderMethod writer;
    std::optional<codec::ReaderMethod> helper;

    Fixture() noexcept {
        types[0] = {.canonical_name = "int", .java_descriptor = "I", .kind = codec::CodecTypeKind::integer, .fields = {}};
        types[0].size = 4; types[0].alignment = 4;
        types[1] = {.canonical_name = "android.graphics.Rect", .java_descriptor = owner, .kind = codec::CodecTypeKind::record, .fields = {}};
        types[1].fields = fields; types[1].size = 16; types[1].alignment = 4;
        types[1].reader = {"readFromParcel", "(Landroid/os/Parcel;)V"};
        types[1].writer = {"writeToParcel", "(Landroid/os/Parcel;I)V"};
        schema.schema_id = "synthetic-record-sha256"; schema.platform = "android17";
        schema.source_revision = "synthetic-reference"; schema.types = types;
        field_refs = {{std::string(owner), "left", "I", false}, {std::string(owner), "top", "I", false},
                      {std::string(owner), "right", "I", false}, {std::string(owner), "bottom", "I", false},
                      {std::string(owner), "vendor", "I", false}};
        method_refs = {{"Landroid/os/Parcel;", "readInt", "()I"}, {"Landroid/os/Parcel;", "writeInt", "(I)V"}};
        reader.key = {std::string(owner), "readFromParcel", "(Landroid/os/Parcel;)V"};
        reader.register_count = 3; reader.input_words = 2; reader.output_words = 1;
        reader.source = "synthetic-reader.dex#dex-sha1=0000000000000000000000000000000000000000";
        writer.key = {std::string(owner), "writeToParcel", "(Landroid/os/Parcel;I)V"};
        writer.register_count = 4; writer.input_words = 3; writer.output_words = 2;
        writer.source = "synthetic-writer.dex#dex-sha1=0000000000000000000000000000000000000000";
        set_reader({0, 1, 2, 3});
        set_writer({0, 1, 2, 3});
    }

    void set_reader(std::initializer_list<std::uint16_t> order) noexcept {
        Assembly assembly;
        for (const auto field : order) {
            assembly.invoke(0, {2}); assembly.one(Instruction::MOVE_RESULT, 0);
            assembly.field(Instruction::IPUT, 0, 1, field);
        }
        assembly.one(Instruction::RETURN_VOID); reader.bytecode = assembly.bytes();
    }
    void set_writer(std::initializer_list<std::uint16_t> order, bool literal_vendor = false) noexcept {
        Assembly assembly;
        for (const auto field : order) {
            if (field == 4 && literal_vendor) assembly.literal(0, 37);
            else assembly.field(Instruction::IGET, 0, 1, field);
            assembly.invoke(1, {2, 0});
        }
        assembly.one(Instruction::RETURN_VOID); writer.bytecode = assembly.bytes();
    }
    [[nodiscard]] codec::CodecDexSource source() noexcept {
        return {
            this,
            [](void* state, const codec::SnapshotMethod& key) noexcept -> std::expected<codec::ReaderMethod, std::string> {
                auto& fixture = *static_cast<Fixture*>(state);
                for (const auto* method : {&fixture.reader, &fixture.writer, fixture.helper ? &*fixture.helper : nullptr}) {
                    if (method && method->key.owner == key.owner && method->key.name == key.name && method->key.descriptor == key.descriptor) return *method;
                }
                return std::unexpected("Synthetic method is absent");
            },
            [](void* state, std::uint32_t, std::uint32_t index) noexcept -> std::expected<codec::SnapshotMethod, std::string> {
                auto& fixture = *static_cast<Fixture*>(state);
                if (index >= fixture.method_refs.size()) return std::unexpected("Synthetic method reference is absent");
                return fixture.method_refs[index];
            },
            [](void* state, std::uint32_t, std::uint32_t index) noexcept -> std::expected<codec::SnapshotField, std::string> {
                auto& fixture = *static_cast<Fixture*>(state);
                if (index >= fixture.field_refs.size()) return std::unexpected("Synthetic field reference is absent");
                return fixture.field_refs[index];
            },
        };
    }
    template<codec::CodecDexTarget Target = NativeTarget>
    [[nodiscard]] std::expected<codec::CodecRecordPlan, codec::CodecBindError> bind(bool read) noexcept {
        return codec::bind_codec_record<Target>(schema, 1,
            read ? codec::CodecOperationRole::read_value : codec::CodecOperationRole::write_value,
            read ? reader.key : writer.key, source());
    }
};

void error(const std::expected<codec::CodecRecordPlan, codec::CodecBindError>& result,
           codec::CodecBindErrorCode code, std::string_view message) noexcept {
    check(!result && result.error().code == code, message);
    if (!result) check(!result.error().method.owner.empty() && !result.error().message.empty(),
                       "Binding errors retain exact method identity and a useful diagnostic");
}

void reordered_and_vendor_fields() noexcept {
    Fixture fixture;
    fixture.set_reader({2, 0, 4, 3, 1});
    const auto reader = fixture.bind(true);
    check(reader.has_value(), "Reader binds actual DEX wire order with a device-only field");
    if (reader) {
        check(reader->schema_id == fixture.schema.schema_id && reader->target_id == NativeTarget::binding().identity && reader->type == 1 &&
              reader->role == codec::CodecOperationRole::read_value && reader->framing == codec::CodecRecordFraming::none,
              "Bound plan retains schema/type/direction and unframed actual bytecode semantics");
        const std::array expected{2u, 1u, codec::no_codec_member, 0u, 3u};
        check(reader->steps.size() == expected.size(), "Device-only read remains an explicit wire operation");
        for (std::size_t index = 0; index < reader->steps.size(); ++index) {
            check(reader->steps[index].member_index == expected[index], "C member index follows exact field identity, never source or wire order");
            check(reader->steps[index].encoding == codec::CodecWireEncoding::int32 &&
                  reader->steps[index].source_method == 0 && reader->steps[index].dex_pc == index * 6,
                  "Wire operation preserves encoding and precise DEX call location");
        }
        check(reader->steps[2].field.name == "vendor" && !reader->steps[2].literal_bits &&
              reader->steps[2].type == codec::no_codec_type, "Vendor read is explicitly discarded without inventing a semantic member");
        check(reader->source_methods.size() == 1 && reader->source_identities ==
              std::vector<std::string>{fixture.reader.source}, "Plan retains owned source method and input provenance");
    }
    fixture.set_writer({2, 0, 4, 3, 1});
    error(fixture.bind(false), codec::CodecBindErrorCode::unproved_write(),
          "Successful vendor reads do not imply a valid vendor writer default");
    fixture.set_writer({2, 0, 4, 3, 1}, true);
    const auto writer = fixture.bind(false);
    check(writer && writer->steps.size() == 5 && writer->steps[2].member_index == codec::no_codec_member &&
          writer->steps[2].literal_bits == 37 && writer->steps[2].field.name.empty(),
          "Writer preserves only the literal value proved by actual DEX instructions");
}

void ambiguous_or_invalid_bindings() noexcept {
    {
        Fixture fixture; fixture.set_reader({0, 1, 2});
        const auto result = fixture.bind(true);
        error(result, codec::CodecBindErrorCode::missing_field(), "All requested semantic fields require actual read dataflow");
        check(!result && result.error().field == "bottom", "Missing-field diagnostic identifies the exact semantic member");
    }
    {
        Fixture fixture; fixture.set_reader({0, 1, 2, 3, 0});
        error(fixture.bind(true), codec::CodecBindErrorCode::duplicate_field(), "Repeated wire writes to a semantic field are not silently collapsed");
    }
    {
        Fixture fixture;
        Assembly body; body.invoke(0, {2}); body.one(Instruction::MOVE_RESULT, 0);
        body.field(Instruction::IPUT, 0, 1, 0); body.field(Instruction::IPUT, 0, 1, 1);
        body.one(Instruction::RETURN_VOID); fixture.reader.bytecode = body.bytes();
        error(fixture.bind(true), codec::CodecBindErrorCode::duplicate_field(), "One wire value cannot alias two unrelated C record fields");
    }
    {
        Fixture fixture; fixture.fields[1].java_descriptor = "J";
        error(fixture.bind(true), codec::CodecBindErrorCode::incompatible_field(), "Same-name field with another Java type cannot bind");
    }
    {
        Fixture fixture; fixture.field_refs[0].owner = "Lvendor/Other;";
        error(fixture.bind(true), codec::CodecBindErrorCode::incompatible_field(), "Same-name field from another owner requires explicit provenance");
    }
    {
        Fixture fixture; fixture.fields[0].member_index = fixture.fields[1].member_index;
        error(fixture.bind(true), codec::CodecBindErrorCode::invalid_schema(), "Duplicate generated C member identities are rejected");
    }
    {
        Fixture fixture; fixture.reader.input_words = 1;
        error(fixture.bind(true), codec::CodecBindErrorCode::invalid_bytecode(), "Invalid method input metadata is rejected before register access");
    }
    {
        Fixture fixture; fixture.reader.output_words = 0;
        error(fixture.bind(true), codec::CodecBindErrorCode::invalid_bytecode(), "Invoke argument counts respect verified CodeItem outgoing words");
    }
    {
        Fixture fixture; fixture.reader.bytecode.pop_back();
        error(fixture.bind(true), codec::CodecBindErrorCode::invalid_bytecode(), "Truncated code units fail in the bounded AOSP decoder");
    }
    {
        Fixture fixture; fixture.reader.try_regions.push_back({0, 1, {}});
        error(fixture.bind(true), codec::CodecBindErrorCode::unsupported_flow(), "Exception-dependent behavior cannot become a linear successful codec");
    }
    {
        Fixture fixture; Assembly body; body.words = {static_cast<std::uint16_t>(Instruction::IF_EQZ), 2};
        body.one(Instruction::RETURN_VOID); fixture.reader.bytecode = body.bytes();
        const auto result = fixture.bind(true);
        error(result, codec::CodecBindErrorCode::unsupported_flow(), "Unsupported branches fail instead of guessing a path or vendor defaults");
        check(!result && result.error().dex_pc == 0, "Unsupported control flow reports its precise DEX position");
    }
    {
        Fixture fixture; fixture.method_refs[0].name = "readStrongBinder";
        error(fixture.bind(true), codec::CodecBindErrorCode::unsupported_flow(), "Method identity includes the exact supported signature");
    }
    {
        Fixture fixture; fixture.schema.abi_version = codec::codec_abi_version + 1;
        error(fixture.bind(true), codec::CodecBindErrorCode::invalid_schema(), "Schema ABI version must match before binding");
    }
}

void delegated_method() noexcept {
    Fixture fixture;
    fixture.helper = fixture.reader;
    fixture.helper->key.name = "readFields";
    fixture.helper->source = "synthetic-helper.dex#dex-sha1=0000000000000000000000000000000000000000";
    fixture.method_refs.push_back(fixture.helper->key);
    Assembly body; body.invoke(2, {1, 2}, Instruction::INVOKE_DIRECT); body.one(Instruction::RETURN_VOID);
    fixture.reader.bytecode = body.bytes(); fixture.reader.output_words = 2;
    const auto result = fixture.bind(true);
    check(result && result->steps.size() == 4 && result->source_methods.size() == 2 &&
          result->steps[0].source_method == 1 && result->source_methods[1].name == "readFields",
          "Exact same-receiver helper delegation retains the actual helper's source identity");
    fixture.method_refs[2] = fixture.reader.key;
    error(fixture.bind(true), codec::CodecBindErrorCode::unsupported_flow(), "Recursive helper delegation is bounded");
}

struct ValueCase {
    std::string_view reader;
    std::string_view writer;
    std::string_view descriptor;
    codec::CodecTypeKind kind;
    codec::CodecWireEncoding encoding;
    Instruction::Code get;
    Instruction::Code put;
    Instruction::Code move_result;
    bool array = false;
};

void supported_values() noexcept {
    const std::array cases{
        ValueCase{"readBoolean", "writeBoolean", "Z", codec::CodecTypeKind::boolean, codec::CodecWireEncoding::boolean, Instruction::IGET_BOOLEAN, Instruction::IPUT_BOOLEAN, Instruction::MOVE_RESULT},
        ValueCase{"readByte", "writeByte", "B", codec::CodecTypeKind::byte, codec::CodecWireEncoding::byte, Instruction::IGET_BYTE, Instruction::IPUT_BYTE, Instruction::MOVE_RESULT},
        ValueCase{"readInt", "writeInt", "I", codec::CodecTypeKind::integer, codec::CodecWireEncoding::int32, Instruction::IGET, Instruction::IPUT, Instruction::MOVE_RESULT},
        ValueCase{"readLong", "writeLong", "J", codec::CodecTypeKind::long_integer, codec::CodecWireEncoding::int64, Instruction::IGET_WIDE, Instruction::IPUT_WIDE, Instruction::MOVE_RESULT_WIDE},
        ValueCase{"readFloat", "writeFloat", "F", codec::CodecTypeKind::floating, codec::CodecWireEncoding::float32, Instruction::IGET, Instruction::IPUT, Instruction::MOVE_RESULT},
        ValueCase{"readDouble", "writeDouble", "D", codec::CodecTypeKind::double_precision, codec::CodecWireEncoding::float64, Instruction::IGET_WIDE, Instruction::IPUT_WIDE, Instruction::MOVE_RESULT_WIDE},
        ValueCase{"readString", "writeString", "Ljava/lang/String;", codec::CodecTypeKind::string, codec::CodecWireEncoding::string16, Instruction::IGET_OBJECT, Instruction::IPUT_OBJECT, Instruction::MOVE_RESULT_OBJECT},
        ValueCase{"readString8", "writeString8", "Ljava/lang/String;", codec::CodecTypeKind::string, codec::CodecWireEncoding::string8, Instruction::IGET_OBJECT, Instruction::IPUT_OBJECT, Instruction::MOVE_RESULT_OBJECT},
        ValueCase{"createBooleanArray", "writeBooleanArray", "[Z", codec::CodecTypeKind::boolean, codec::CodecWireEncoding::boolean_array, Instruction::IGET_OBJECT, Instruction::IPUT_OBJECT, Instruction::MOVE_RESULT_OBJECT, true},
        ValueCase{"createByteArray", "writeByteArray", "[B", codec::CodecTypeKind::byte, codec::CodecWireEncoding::byte_array, Instruction::IGET_OBJECT, Instruction::IPUT_OBJECT, Instruction::MOVE_RESULT_OBJECT, true},
        ValueCase{"createCharArray", "writeCharArray", "[C", codec::CodecTypeKind::character, codec::CodecWireEncoding::char_array, Instruction::IGET_OBJECT, Instruction::IPUT_OBJECT, Instruction::MOVE_RESULT_OBJECT, true},
        ValueCase{"createIntArray", "writeIntArray", "[I", codec::CodecTypeKind::integer, codec::CodecWireEncoding::int32_array, Instruction::IGET_OBJECT, Instruction::IPUT_OBJECT, Instruction::MOVE_RESULT_OBJECT, true},
        ValueCase{"createLongArray", "writeLongArray", "[J", codec::CodecTypeKind::long_integer, codec::CodecWireEncoding::int64_array, Instruction::IGET_OBJECT, Instruction::IPUT_OBJECT, Instruction::MOVE_RESULT_OBJECT, true},
        ValueCase{"createFloatArray", "writeFloatArray", "[F", codec::CodecTypeKind::floating, codec::CodecWireEncoding::float32_array, Instruction::IGET_OBJECT, Instruction::IPUT_OBJECT, Instruction::MOVE_RESULT_OBJECT, true},
        ValueCase{"createDoubleArray", "writeDoubleArray", "[D", codec::CodecTypeKind::double_precision, codec::CodecWireEncoding::float64_array, Instruction::IGET_OBJECT, Instruction::IPUT_OBJECT, Instruction::MOVE_RESULT_OBJECT, true},
    };
    for (const auto& item : cases) {
        Fixture fixture;
        fixture.fields[0] = {"value", item.descriptor, 0, 0, 0, 0};
        fixture.types[0].kind = item.kind;
        fixture.types[0].java_descriptor = item.descriptor;
        fixture.types[1].fields = std::span(fixture.fields).first(1);
        std::array<codec::CodecTypeBinding, 3> extended{};
        if (item.array) {
            extended[0] = fixture.types[0]; extended[0].java_descriptor = item.descriptor.substr(1);
            extended[1] = fixture.types[1]; extended[2] = {.canonical_name = "array", .java_descriptor = item.descriptor, .kind = codec::CodecTypeKind::dynamic_array, .fields = {}};
            extended[2].element_type = 0;
            fixture.fields[0].type = 2; fixture.schema.types = extended;
        }
        fixture.field_refs[0] = {std::string(Fixture::owner), "value", std::string(item.descriptor), false};
        fixture.method_refs[0] = {"Landroid/os/Parcel;", std::string(item.reader), "()" + std::string(item.descriptor)};
        fixture.method_refs[1] = {"Landroid/os/Parcel;", std::string(item.writer), "(" + std::string(item.descriptor) + ")V"};
        fixture.reader.register_count = 4;
        fixture.writer.register_count = 5;
        fixture.writer.output_words = 3;
        Assembly read;
        read.invoke(0, {3}); read.one(item.move_result, 0); read.field(item.put, 0, 2, 0); read.one(Instruction::RETURN_VOID);
        fixture.reader.bytecode = read.bytes();
        Assembly write;
        write.field(item.get, 0, 2, 0);
        if (item.move_result == Instruction::MOVE_RESULT_WIDE) write.invoke(1, {3, 0, 1});
        else write.invoke(1, {3, 0});
        write.one(Instruction::RETURN_VOID); fixture.writer.bytecode = write.bytes();
        const auto reader = fixture.bind(true);
        check(reader && reader->steps.size() == 1 && reader->steps.front().encoding == item.encoding,
              "Primitive, string and array read dataflow retains its exact encoding");
        const auto writer = fixture.bind(false);
        check(writer && writer->steps.size() == 1 && writer->steps.front().encoding == item.encoding,
              "Primitive, string and array write dataflow retains its exact encoding");
    }
}

void register_and_type_edges() noexcept {
    {
        Fixture fixture;
        Assembly reader;
        Assembly writer;
        for (std::uint16_t field = 0; field < 4; ++field) {
            reader.invoke_range(0, 2, 1); reader.one(Instruction::MOVE_RESULT, 0);
            reader.field(Instruction::IPUT, 0, 1, field);
            writer.field(Instruction::IGET, 3, 1, field); writer.invoke_range(1, 2, 2);
        }
        reader.one(Instruction::RETURN_VOID); writer.one(Instruction::RETURN_VOID);
        fixture.reader.bytecode = reader.bytes(); fixture.writer.bytecode = writer.bytes();
        check(fixture.bind(true).has_value() && fixture.bind(false).has_value(),
              "AOSP range-invoke operands bind the same scalar read/write dataflow");
    }
    {
        Fixture fixture;
        Assembly body;
        body.invoke(0, {2}); body.one(Instruction::MOVE_RESULT_OBJECT, 0);
        body.one(Instruction::RETURN_VOID); fixture.reader.bytecode = body.bytes();
        error(fixture.bind(true), codec::CodecBindErrorCode::invalid_bytecode(),
              "Object move-result cannot reinterpret a scalar Parcel result");
    }
    {
        Fixture fixture;
        fixture.reader.register_count = 4;
        fixture.method_refs[0] = {"Landroid/os/Parcel;", "readLong", "()J"};
        fixture.field_refs[0].descriptor = "J";
        Assembly body;
        body.invoke(0, {3}); body.one(Instruction::MOVE_RESULT_WIDE, 0);
        body.literal(1, 7); body.field(Instruction::IPUT_WIDE, 0, 2, 0);
        body.one(Instruction::RETURN_VOID); fixture.reader.bytecode = body.bytes();
        error(fixture.bind(true), codec::CodecBindErrorCode::invalid_bytecode(),
              "Overwriting either half invalidates the tracked wide value");
    }
    {
        Fixture fixture;
        fixture.reader.register_count = 65535;
        error(fixture.bind(true), codec::CodecBindErrorCode::invalid_bytecode(),
              "Unreasonable register files fail before allocating symbolic storage");
    }
    {
        Fixture fixture;
        std::array<codec::CodecTypeBinding, 3> types{fixture.types[0], fixture.types[1], fixture.types[0]};
        types[0].kind = codec::CodecTypeKind::enumeration;
        types[0].canonical_name = "fixture.Mode"; types[0].java_descriptor = "Lfixture/Mode;";
        types[0].element_type = 2;
        fixture.schema.types = types;
        const auto reader = fixture.bind(true);
        const auto writer = fixture.bind(false);
        check(reader && writer && reader->steps.front().type == 0 && writer->steps.front().type == 0,
              "Enum fields preserve semantic type identity while binding the compatible Java backing type");
        types[0].element_type = 0;
        error(fixture.bind(true), codec::CodecBindErrorCode::incompatible_field(),
              "Cyclic enum backing metadata fails without unbounded traversal");
    }
    {
        Fixture fixture; fixture.types[0].kind = codec::CodecTypeKind::byte;
        error(fixture.bind(true), codec::CodecBindErrorCode::incompatible_field(),
              "Generated byte storage cannot masquerade as a projected Java int field");
    }
}

void validate_owned_plans() noexcept {
    Fixture fixture;
    const auto reader = fixture.bind(true);
    const auto writer = fixture.bind(false);
    check(reader && writer, "Valid baseline plans are available for independent IR validation");
    if (!reader || !writer) return;
    const auto rejected = [&](const codec::CodecRecordPlan& plan, codec::CodecBindErrorCode code,
                              std::string_view message) noexcept {
        const auto result = codec::validate_codec_record_plan<NativeTarget>(fixture.schema, plan);
        check(!result && result.error().code == code && !result.error().message.empty(), message);
    };
    {
        auto plan = *reader; plan.schema_id = "another-schema";
        rejected(plan, codec::CodecBindErrorCode::invalid_schema(), "Owned plan retains the exact generated schema identity");
    }
    {
        auto plan = *reader; plan.type = codec::no_codec_type;
        rejected(plan, codec::CodecBindErrorCode::invalid_schema(), "Owned plan cannot index outside semantic types");
    }
    {
        auto plan = *reader; plan.role = codec::CodecOperationRole::read_reply;
        rejected(plan, codec::CodecBindErrorCode::invalid_schema(), "A DEX value plan cannot replace a method reply operation");
    }
    {
        auto plan = *reader; plan.framing = codec::CodecRecordFraming::sized_parcelable;
        rejected(plan, codec::CodecBindErrorCode::invalid_schema(), "Unframed DEX dataflow cannot acquire invented AIDL framing");
    }
    {
        auto plan = *reader; plan.method.name = "differentReader";
        rejected(plan, codec::CodecBindErrorCode::invalid_schema(), "Root method must equal the exact generated record entry");
    }
    {
        auto plan = *reader; plan.source_methods.clear();
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Source methods cannot be omitted");
    }
    {
        auto plan = *reader; plan.source_identities.clear();
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Source methods and identities have equal cardinality");
    }
    for (const std::string_view source : {"", "source.dex", "source.dex#dex-sha1=1234",
             "source.dex#dex-sha1=000000000000000000000000000000000000000x",
             "source.dex#dex-sha1=0000000000000000000000000000000000000000;container-offset="}) {
        auto plan = *reader; plan.source_identities[0] = source;
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Provenance requires a complete bounded DEX hash identity");
    }
    {
        auto plan = *reader;
        plan.source_identities[0] += ";container-offset=4096";
        check(codec::validate_codec_record_plan<NativeTarget>(fixture.schema, plan).has_value(),
              "Verified DEX container provenance retains its header offset");
    }
    {
        auto plan = *reader; plan.source_methods.push_back(plan.method);
        plan.source_methods.back().owner = "Lvendor/Other;";
        plan.source_identities.push_back(plan.source_identities.front());
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Helper source cannot silently change the projected Java owner");
    }
    {
        auto plan = *reader; plan.source_methods.push_back(plan.method);
        plan.source_identities.push_back("other.dex#dex-sha1=1111111111111111111111111111111111111111");
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "The same exact method cannot have conflicting source identities");
    }
    {
        auto plan = *reader; plan.source_methods.resize(33, plan.method);
        plan.source_identities.resize(33, plan.source_identities.front());
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Source method provenance is bounded before traversal");
    }
    {
        auto plan = *reader; plan.steps.resize(4097, plan.steps.front());
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Wire plan size is bounded before lowering");
    }
    {
        auto plan = *reader; plan.steps.front().source_method = 1;
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Every step references one exact available source method");
    }
    {
        auto plan = *reader; plan.steps.front().dex_pc = std::numeric_limits<std::uint32_t>::max();
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "DEX positions respect the bounded decoder extent");
    }
    {
        auto plan = *reader; plan.steps[1].dex_pc = plan.steps[0].dex_pc;
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Steps preserve each source method's strict instruction order");
    }
    {
        auto plan = *reader; plan.steps.front().encoding = static_cast<codec::CodecWireEncoding>(-1);
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Unknown encodings fail before constructing an LLVM type");
    }
    {
        auto plan = *reader; plan.steps.front().encoding = codec::CodecWireEncoding::int64;
        rejected(plan, codec::CodecBindErrorCode::incompatible_field(), "Wire scalar width must match the actual Java/C member");
    }
    {
        auto plan = *reader; plan.steps.front().field.owner = "Lvendor/Other;";
        rejected(plan, codec::CodecBindErrorCode::incompatible_field(), "Same-named foreign fields cannot enter a native plan");
    }
    {
        auto plan = *reader; plan.steps.front().field.is_static = true;
        rejected(plan, codec::CodecBindErrorCode::incompatible_field(), "Static fields cannot masquerade as instance C members");
    }
    {
        auto plan = *reader; plan.steps.front().field.name.clear();
        rejected(plan, codec::CodecBindErrorCode::incompatible_field(), "Partial field identities are rejected");
    }
    {
        auto plan = *reader; plan.steps.front().literal_bits = 0;
        rejected(plan, codec::CodecBindErrorCode::incompatible_field(), "Bound fields cannot also claim a literal source");
    }
    {
        auto plan = *reader; plan.steps.front().type = 1;
        rejected(plan, codec::CodecBindErrorCode::incompatible_field(), "Member and type IDs must agree with one semantic field");
    }
    {
        auto plan = *reader; plan.steps.front().member_index = codec::no_codec_member;
        plan.steps.front().type = codec::no_codec_type;
        rejected(plan, codec::CodecBindErrorCode::incompatible_field(), "Requested semantic fields cannot be silently discarded");
    }
    {
        auto plan = *reader; const auto pc = plan.steps[1].dex_pc;
        plan.steps[1] = plan.steps[0]; plan.steps[1].dex_pc = pc;
        rejected(plan, codec::CodecBindErrorCode::duplicate_field(), "Every semantic member has one unique wire binding");
    }
    {
        auto plan = *reader; plan.steps.pop_back();
        rejected(plan, codec::CodecBindErrorCode::missing_field(), "All requested semantic fields remain required at lowering");
    }
    codec::CodecWireStep extra;
    extra.dex_pc = reader->steps.back().dex_pc + 3;
    {
        auto plan = *reader; extra.encoding = static_cast<codec::CodecWireEncoding>(-1);
        plan.steps.push_back(extra);
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Discarded vendor reads still require a known encoding");
        extra.encoding = codec::CodecWireEncoding::int32;
    }
    {
        auto plan = *reader; extra.literal_bits = 0; plan.steps.push_back(extra);
        rejected(plan, codec::CodecBindErrorCode::invalid_bytecode(), "Discarded reads cannot contain invented literal defaults");
        extra.literal_bits.reset();
    }
    const std::array reference_encodings{codec::CodecWireEncoding::string16, codec::CodecWireEncoding::string8,
        codec::CodecWireEncoding::boolean_array, codec::CodecWireEncoding::byte_array, codec::CodecWireEncoding::char_array,
        codec::CodecWireEncoding::int32_array, codec::CodecWireEncoding::int64_array,
        codec::CodecWireEncoding::float32_array, codec::CodecWireEncoding::float64_array};
    extra.dex_pc = writer->steps.back().dex_pc + 3;
    for (const auto encoding : reference_encodings) {
        auto plan = *writer; extra.encoding = encoding; extra.literal_bits = 0; plan.steps.push_back(extra);
        check(codec::validate_codec_record_plan<NativeTarget>(fixture.schema, plan).has_value(), "A proven null vendor reference can be written");
        plan.steps.back().literal_bits = 1;
        rejected(plan, codec::CodecBindErrorCode::unproved_write(), "Non-null vendor reference values cannot be invented from raw bits");
    }
    struct LiteralCase { codec::CodecWireEncoding encoding; std::uint64_t bits; bool accepted; };
    const std::array literals{
        LiteralCase{codec::CodecWireEncoding::int32, UINT32_MAX, true},
        LiteralCase{codec::CodecWireEncoding::int32, UINT64_MAX, false},
        LiteralCase{codec::CodecWireEncoding::float32, UINT64_MAX, false},
        LiteralCase{codec::CodecWireEncoding::int64, UINT64_MAX, true},
        LiteralCase{codec::CodecWireEncoding::float64, UINT64_MAX, true},
        LiteralCase{codec::CodecWireEncoding::boolean, 1, true},
        LiteralCase{codec::CodecWireEncoding::boolean, 2, false},
        LiteralCase{codec::CodecWireEncoding::byte, 127, true},
        LiteralCase{codec::CodecWireEncoding::byte, 128, false},
        LiteralCase{codec::CodecWireEncoding::byte, UINT32_MAX, true},
        LiteralCase{codec::CodecWireEncoding::byte, UINT64_MAX, false},
    };
    for (const auto& item : literals) {
        auto plan = *writer; extra.encoding = item.encoding; extra.literal_bits = item.bits; plan.steps.push_back(extra);
        const auto result = codec::validate_codec_record_plan<NativeTarget>(fixture.schema, plan);
        check(result.has_value() == item.accepted, "Vendor literal bit widths and Boolean/byte canonical forms are checked");
    }
    {
        fixture.reader.is_static = true;
        error(fixture.bind(true), codec::CodecBindErrorCode::invalid_bytecode(), "Actual static methods fail at verified-source binding");
    }
}

void proven_null_writer() noexcept {
    Fixture fixture;
    fixture.method_refs.push_back({"Landroid/os/Parcel;", "writeString", "(Ljava/lang/String;)V"});
    for (const std::int16_t literal : {0, 7}) {
        Assembly body;
        for (std::uint16_t field = 0; field < fixture.fields.size(); ++field) {
            body.field(Instruction::IGET, 0, 1, field); body.invoke(1, {2, 0});
        }
        body.literal(0, literal); body.invoke(2, {2, 0}); body.one(Instruction::RETURN_VOID);
        fixture.writer.bytecode = body.bytes();
        const auto result = fixture.bind(false);
        if (literal == 0) check(result && result->steps.back().literal_bits == 0 &&
            result->steps.back().encoding == codec::CodecWireEncoding::string16,
            "Actual DEX zero literal can prove a vendor null string write");
        else error(result, codec::CodecBindErrorCode::unproved_write(), "A nonzero DEX literal is not a native Java object reference");
    }
}

// This is a test profile, not a second supported Android backend. Renamed
// methods/owner and a flags-before-Parcel entry prove that common analysis does
// not retain the Android 17 identity or input register conventions.
struct AlternateTarget final {
    inline static int binding_calls = 0;
    [[nodiscard]] static codec::CodecDexTargetBinding binding() noexcept {
        ++binding_calls;
        return {.identity = "fixture-layout-v2", .platform = "fixture-platform",
            .parcel_descriptor = "Lfixture/ParcelBytes;",
            .reader = codec::CodecDexEntryBinding{"decodeFields", "(Lfixture/ParcelBytes;)V", 2, 1, std::nullopt},
            .writer = codec::CodecDexEntryBinding{"encodeFields", "(ILfixture/ParcelBytes;)V", 3, 2, 1},
            .operations = operations};
    }
    inline static constexpr std::array operations{
        codec::CodecDexOperationBinding{codec::CodecOperationRole::read_value,
            "takeWord", "()I", "I", codec::CodecWireEncoding::int32},
        codec::CodecDexOperationBinding{codec::CodecOperationRole::write_value,
            "appendWord", "(I)V", "I", codec::CodecWireEncoding::int32},
    };
};
struct MutableTarget final {
    inline static codec::CodecDexTargetBinding value;
    [[nodiscard]] static codec::CodecDexTargetBinding binding() noexcept { return value; }
};
struct AliasOnlyTarget { using Binding = codec::CodecDexTargetBinding; };
struct WrongTargetResult { static int binding() noexcept; };
struct ThrowingTarget { static codec::CodecDexTargetBinding binding() noexcept(false); };
static_assert(codec::CodecDexTarget<AlternateTarget> && codec::CodecDexTarget<MutableTarget>);
static_assert(!codec::CodecDexTarget<AliasOnlyTarget> && !codec::CodecDexTarget<WrongTargetResult>);
static_assert(!codec::CodecDexTarget<ThrowingTarget>);

void versioned_target_seam() noexcept {
    Fixture fixture;
    const auto target = AlternateTarget::binding();
    fixture.schema.platform = target.platform;
    fixture.types[1].canonical_name = "fixture.Box";
    fixture.types[1].java_descriptor = "Lfixture/Box;";
    fixture.types[1].reader = {target.reader->name, target.reader->descriptor};
    fixture.types[1].writer = {target.writer->name, target.writer->descriptor};
    fixture.reader.key = {"Lfixture/Box;", std::string(target.reader->name), std::string(target.reader->descriptor)};
    fixture.writer.key = {"Lfixture/Box;", std::string(target.writer->name), std::string(target.writer->descriptor)};
    for (auto& field : fixture.field_refs) field.owner = "Lfixture/Box;";
    fixture.method_refs[0] = {std::string(target.parcel_descriptor), "takeWord", "()I"};
    fixture.method_refs[1] = {std::string(target.parcel_descriptor), "appendWord", "(I)V"};
    Assembly writer;
    for (std::uint16_t field = 0; field < 4; ++field) {
        writer.field(Instruction::IGET, 0, 1, field);
        writer.invoke(1, {3, 0});
    }
    writer.one(Instruction::RETURN_VOID); fixture.writer.bytecode = writer.bytes();
    const auto before = AlternateTarget::binding_calls;
    const auto read = fixture.bind<AlternateTarget>(true);
    const auto write = fixture.bind<AlternateTarget>(false);
    check(read && write && read->steps.size() == 4 && write->steps.size() == 4,
          "Common binding uses renamed target methods, a different Parcel owner and swapped writer slots");
    check(AlternateTarget::binding_calls == before + 2, "Target contract accepts and calls a runtime metadata provider");
    if (read && write) {
        check(read->target_id == target.identity && write->method.name == "encodeFields",
              "Owned plan retains its selected target and exact declared entry");
        check(codec::validate_codec_record_plan<AlternateTarget>(fixture.schema, *write).has_value(),
              "Owned plan validation uses the same explicit target metadata");
        auto other_identity = *write; other_identity.target_id = "another-target";
        check(!codec::validate_codec_record_plan<AlternateTarget>(fixture.schema, other_identity),
              "An owned plan cannot silently change primitive target semantics");
        check(!codec::validate_codec_record_plan<NativeTarget>(fixture.schema, *write),
              "A plan for a different target is rejected before native lowering");
    }
    error(fixture.bind(true), codec::CodecBindErrorCode::invalid_schema(),
          "The Android 17 target does not accept a renamed fixture profile");
    fixture.helper = fixture.writer;
    fixture.helper->key.name = "encodeBody";
    fixture.method_refs.push_back(fixture.helper->key);
    Assembly delegated;
    delegated.invoke(2, {1, 2, 3}, Instruction::INVOKE_DIRECT);
    delegated.one(Instruction::RETURN_VOID);
    fixture.writer.bytecode = delegated.bytes(); fixture.writer.output_words = 3;
    const auto helper = fixture.bind<AlternateTarget>(false);
    check(helper && helper->source_methods.size() == 2 && helper->steps.size() == 4,
          "Helper delegation checks flags and Parcel at target-declared slots");
    delegated.words.clear(); delegated.invoke(2, {1, 3, 2}, Instruction::INVOKE_DIRECT);
    delegated.one(Instruction::RETURN_VOID); fixture.writer.bytecode = delegated.bytes();
    error(fixture.bind<AlternateTarget>(false), codec::CodecBindErrorCode::unsupported_flow(),
          "Helper delegation cannot swap the target's flags and Parcel values");
    fixture.writer.bytecode = writer.bytes(); fixture.writer.output_words = 2;
    fixture.types[1].reader.name = "notTheDeclaredReader";
    error(fixture.bind<AlternateTarget>(true), codec::CodecBindErrorCode::invalid_schema(),
          "Schema entry metadata is matched rather than replaced by target naming guesses");
    fixture.types[1].reader.name = target.reader->name;
    fixture.reader.key.name = "anotherActualReader";
    error(fixture.bind<AlternateTarget>(true), codec::CodecBindErrorCode::invalid_schema(),
          "Actual root method must match both target and generated entry metadata");
    fixture.reader.key.name = target.reader->name;
    MutableTarget::value = target;
    MutableTarget::value.writer.reset();
    check(fixture.bind<MutableTarget>(true).has_value(), "An independently supported reader needs no writer capability");
    error(fixture.bind<MutableTarget>(false), codec::CodecBindErrorCode::invalid_schema(),
          "An absent writer capability is reported rather than guessed");
    MutableTarget::value = target;
    MutableTarget::value.writer->flags_input_word = 0;
    error(fixture.bind<MutableTarget>(false), codec::CodecBindErrorCode::invalid_schema(),
          "A target cannot alias a flags input with its receiver");
    MutableTarget::value = target;
    MutableTarget::value.writer->parcel_input_word = 1;
    error(fixture.bind<MutableTarget>(false), codec::CodecBindErrorCode::invalid_schema(),
          "A target cannot alias its Parcel and flags input words");
    MutableTarget::value = target;
    MutableTarget::value.writer->descriptor = "(Lfixture/ParcelBytes;I)V";
    error(fixture.bind<MutableTarget>(false), codec::CodecBindErrorCode::invalid_schema(),
          "Entry descriptor must agree with the target's declared input layout");
    auto operations = AlternateTarget::operations;
    MutableTarget::value = target; MutableTarget::value.operations = operations;
    operations[0].encoding = static_cast<codec::CodecWireEncoding>(-1);
    operations[0].value_descriptor = ""; operations[0].descriptor = "()";
    error(fixture.bind<MutableTarget>(true), codec::CodecBindErrorCode::invalid_schema(),
          "Malformed target encoding cannot introduce an unknown discarded operation");
}

void framework_rect(int argc, char** argv) noexcept {
    if (argc == 1) return;
    codec::DexCatalog catalog;
    bool found = false;
    for (int index = 1; index < argc; ++index) {
        std::ifstream input(argv[index], std::ios::binary);
        check(static_cast<bool>(input), "Authorized framework DEX fixture is readable");
        if (!input) return;
        codec::DexImage image{argv[index], std::filesystem::path(argv[index]).filename().string(), {}};
        image.bytes.assign(std::istreambuf_iterator<char>(input), {});
        auto added = catalog.add_image(image, Fixture::owner);
        check(added.has_value(), "Framework DEX passes the actual AOSP loader and verifier");
        if (!added) { std::fprintf(stderr, "%s\n", added.error().c_str()); return; }
        found |= *added;
    }
    check(found, "Supplied framework fixture contains the requested Android Rect definition");
    if (!found) return;
    Fixture projection;
    for (const auto role : {codec::CodecOperationRole::read_value, codec::CodecOperationRole::write_value}) {
        const auto& method = role == codec::CodecOperationRole::read_value ? projection.reader.key : projection.writer.key;
        const auto plan = codec::bind_codec_record<NativeTarget>(projection.schema, 1, role, method, catalog);
        check(plan && plan->steps.size() == 4, "Actual framework Rect binds all four semantic values");
        if (!plan) { std::fprintf(stderr, "%s\n", plan.error().message.c_str()); continue; }
        const std::array names{"left", "top", "right", "bottom"};
        const std::array members{1u, 3u, 2u, 0u};
        for (std::size_t index = 0; index < names.size(); ++index) {
            check(plan->steps[index].field.name == names[index] && plan->steps[index].member_index == members[index],
                  "Actual framework field dataflow maps independently of the generated C member order");
        }
        check(plan->source_identities.size() == 1 && plan->source_identities.front().contains("#dex-sha1="),
              "Actual plan retains verified DEX archive-entry hash provenance");
        std::printf("Framework Rect %s: %s\n", method.name.c_str(), plan->source_identities.front().c_str());
    }
}

} // namespace

int main(int argc, char** argv) noexcept {
    reordered_and_vendor_fields();
    ambiguous_or_invalid_bindings();
    delegated_method();
    supported_values();
    register_and_type_edges();
    validate_owned_plans();
    proven_null_writer();
    versioned_target_seam();
    framework_rect(argc, argv);
    std::printf("Codec DEX binding: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
