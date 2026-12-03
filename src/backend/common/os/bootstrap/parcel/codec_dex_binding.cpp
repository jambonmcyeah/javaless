#include "backend/common/os/bootstrap/parcel/codec_dex_binding.hpp"

#include "backend/common/os/bootstrap/dex/dex_instruction_decoder.hpp"

#include <dex/dex_instruction-inl.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace backend::common::os::detail {
namespace {

using Instruction = art::Instruction;
inline constexpr std::size_t max_codec_registers = 4096;
inline constexpr std::size_t max_codec_methods = 32;
inline constexpr std::size_t max_codec_steps = 4096;
inline constexpr std::size_t max_codec_types = 8192;
inline constexpr std::size_t max_codec_name_bytes = 1024;
inline constexpr std::size_t max_codec_source_bytes = 8192;
inline constexpr std::size_t dex_hash_characters = 40;
[[nodiscard]] bool same_method(const SnapshotMethod& left, const SnapshotMethod& right) noexcept {
    return left.owner == right.owner && left.name == right.name && left.descriptor == right.descriptor;
}

[[nodiscard]] std::uint32_t value_words(std::string_view descriptor) noexcept {
    return descriptor == "J" || descriptor == "D" ? 2u : 1u;
}

[[nodiscard]] bool is_reference(std::string_view descriptor) noexcept {
    return !descriptor.empty() && (descriptor.front() == 'L' || descriptor.front() == '[');
}

[[nodiscard]] bool field_opcode_matches(Instruction::Code opcode, std::string_view descriptor) noexcept {
    switch (opcode) {
    case Instruction::IGET: case Instruction::IPUT:
        return descriptor == "I" || descriptor == "F";
    case Instruction::IGET_WIDE: case Instruction::IPUT_WIDE:
        return descriptor == "J" || descriptor == "D";
    case Instruction::IGET_OBJECT: case Instruction::IPUT_OBJECT:
        return is_reference(descriptor);
    case Instruction::IGET_BOOLEAN: case Instruction::IPUT_BOOLEAN:
        return descriptor == "Z";
    case Instruction::IGET_BYTE: case Instruction::IPUT_BYTE:
        return descriptor == "B";
    case Instruction::IGET_CHAR: case Instruction::IPUT_CHAR:
        return descriptor == "C";
    case Instruction::IGET_SHORT: case Instruction::IPUT_SHORT:
        return descriptor == "S";
    default:
        return false;
    }
}

[[nodiscard]] bool invoke_opcode(Instruction::Code opcode) noexcept {
    return (opcode >= Instruction::INVOKE_VIRTUAL && opcode <= Instruction::INVOKE_INTERFACE) ||
           (opcode >= Instruction::INVOKE_VIRTUAL_RANGE && opcode <= Instruction::INVOKE_INTERFACE_RANGE);
}

[[nodiscard]] bool move_result_opcode(Instruction::Code opcode) noexcept {
    return opcode == Instruction::MOVE_RESULT || opcode == Instruction::MOVE_RESULT_WIDE ||
           opcode == Instruction::MOVE_RESULT_OBJECT;
}

enum class ValueKind { unknown, receiver, parcel, flags, read_value, field, literal, wide_tail };

struct Value {
    ValueKind kind = ValueKind::unknown;
    std::uint32_t index = 0;
    std::uint32_t words = 1;
    std::string descriptor;
    SnapshotField field;
    std::uint64_t bits = 0;
};

[[nodiscard]] std::optional<CodecTypeKind> effective_kind(const CodecSchemaBinding& schema, std::uint32_t type) noexcept {
    for (std::size_t count = 0; count < schema.types.size(); ++count) {
        if (type >= schema.types.size()) return {};
        const auto& value = schema.types[type];
        if (value.kind != CodecTypeKind::enumeration) return value.kind;
        type = value.element_type;
    }
    return {};
}

[[nodiscard]] bool compatible_java_type(const CodecSchemaBinding& schema, std::uint32_t type, std::string_view descriptor) noexcept {
    for (std::size_t count = 0; count < schema.types.size(); ++count) {
        if (type >= schema.types.size()) return false;
        const auto& value = schema.types[type];
        if (value.kind == CodecTypeKind::enumeration) { type = value.element_type; continue; }
        if (value.kind == CodecTypeKind::dynamic_array || value.kind == CodecTypeKind::fixed_array) {
            if (!descriptor.starts_with('[')) return false;
            descriptor.remove_prefix(1);
            type = value.element_type;
            continue;
        }
        switch (value.kind) {
        case CodecTypeKind::boolean: return descriptor == "Z";
        case CodecTypeKind::byte: return descriptor == "B";
        case CodecTypeKind::character: return descriptor == "C";
        case CodecTypeKind::integer: return descriptor == "I";
        case CodecTypeKind::long_integer: return descriptor == "J";
        case CodecTypeKind::floating: return descriptor == "F";
        case CodecTypeKind::double_precision: return descriptor == "D";
        case CodecTypeKind::string: return descriptor == "Ljava/lang/String;";
        default: return false;
        }
    }
    return false;
}

[[nodiscard]] bool compatible_type(const CodecSchemaBinding& schema, std::uint32_t type, CodecWireEncoding encoding) noexcept {
    const auto kind = effective_kind(schema, type);
    if (!kind) return false;
    switch (encoding) {
    case CodecWireEncoding::int32:
        return *kind == CodecTypeKind::integer || *kind == CodecTypeKind::byte ||
               *kind == CodecTypeKind::character;
    case CodecWireEncoding::int64: return *kind == CodecTypeKind::long_integer;
    case CodecWireEncoding::float32: return *kind == CodecTypeKind::floating;
    case CodecWireEncoding::float64: return *kind == CodecTypeKind::double_precision;
    case CodecWireEncoding::boolean: return *kind == CodecTypeKind::boolean;
    case CodecWireEncoding::byte: return *kind == CodecTypeKind::byte;
    case CodecWireEncoding::string16: case CodecWireEncoding::string8:
        return *kind == CodecTypeKind::string;
    default:
        break;
    }
    if (*kind != CodecTypeKind::dynamic_array || type >= schema.types.size()) return false;
    const auto element = effective_kind(schema, schema.types[type].element_type);
    if (!element) return false;
    switch (encoding) {
    case CodecWireEncoding::boolean_array: return *element == CodecTypeKind::boolean;
    case CodecWireEncoding::byte_array: return *element == CodecTypeKind::byte;
    case CodecWireEncoding::char_array: return *element == CodecTypeKind::character;
    case CodecWireEncoding::int32_array: return *element == CodecTypeKind::integer;
    case CodecWireEncoding::int64_array: return *element == CodecTypeKind::long_integer;
    case CodecWireEncoding::float32_array: return *element == CodecTypeKind::floating;
    case CodecWireEncoding::float64_array: return *element == CodecTypeKind::double_precision;
    default: return false;
    }
}


[[nodiscard]] bool bounded_name(std::string_view text) noexcept {
    return !text.empty() && text.size() <= max_codec_name_bytes && text.find('\0') == std::string_view::npos;
}

[[nodiscard]] bool source_identity(std::string_view text) noexcept {
    constexpr std::string_view marker = "#dex-sha1=";
    constexpr std::string_view container = ";container-offset=";
    if (text.size() > max_codec_source_bytes || text.find('\0') != std::string_view::npos) return false;
    const auto start = text.rfind(marker);
    if (start == std::string_view::npos || start == 0) return false;
    text.remove_prefix(start + marker.size());
    if (text.size() < dex_hash_characters || !std::ranges::all_of(text.substr(0, dex_hash_characters), [](char c) noexcept {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    })) return false;
    text.remove_prefix(dex_hash_characters);
    if (text.empty()) return true;
    if (!text.starts_with(container)) return false;
    text.remove_prefix(container.size());
    return !text.empty() && std::ranges::all_of(text, [](char c) noexcept { return c >= '0' && c <= '9'; });
}

[[nodiscard]] std::string_view wire_value_descriptor(CodecWireEncoding encoding) noexcept {
    switch (encoding) {
    case CodecWireEncoding::int32: return "I";
    case CodecWireEncoding::int64: return "J";
    case CodecWireEncoding::float32: return "F";
    case CodecWireEncoding::float64: return "D";
    case CodecWireEncoding::boolean: return "Z";
    case CodecWireEncoding::byte: return "B";
    case CodecWireEncoding::string16: case CodecWireEncoding::string8: return "Ljava/lang/String;";
    case CodecWireEncoding::boolean_array: return "[Z";
    case CodecWireEncoding::byte_array: return "[B";
    case CodecWireEncoding::char_array: return "[C";
    case CodecWireEncoding::int32_array: return "[I";
    case CodecWireEncoding::int64_array: return "[J";
    case CodecWireEncoding::float32_array: return "[F";
    case CodecWireEncoding::float64_array: return "[D";
    }
    return {};
}

[[nodiscard]] bool wire_field_descriptor(CodecWireEncoding encoding, std::string_view descriptor) noexcept {
    const auto value = wire_value_descriptor(encoding);
    return !value.empty() && (value == descriptor ||
        (encoding == CodecWireEncoding::int32 && (descriptor == "B" || descriptor == "C")));
}

[[nodiscard]] bool valid_entry_binding(const CodecDexEntryBinding& entry, std::string_view parcel) noexcept {
    const auto inputs = entry.flags_input_word ? 3u : 2u;
    if (!bounded_name(entry.name) || entry.name == "<clinit>" || !bounded_name(entry.descriptor) ||
        entry.input_words != inputs || entry.parcel_input_word == 0 || entry.parcel_input_word >= inputs ||
        (entry.flags_input_word && (*entry.flags_input_word == 0 || *entry.flags_input_word >= inputs ||
                                   *entry.flags_input_word == entry.parcel_input_word))) return false;
    std::string descriptor = "(";
    for (std::uint32_t slot = 1; slot < inputs; ++slot)
        descriptor += slot == entry.parcel_input_word ? parcel : "I";
    descriptor += ")V";
    return entry.descriptor == descriptor;
}

[[nodiscard]] bool valid_target_binding(const CodecDexTargetBinding& target) noexcept {
    if (!bounded_name(target.identity) || !bounded_name(target.platform) ||
        !bounded_name(target.parcel_descriptor) || !target.parcel_descriptor.starts_with('L') ||
        !target.parcel_descriptor.ends_with(';') || (!target.reader && !target.writer) ||
        (target.reader && !valid_entry_binding(*target.reader, target.parcel_descriptor)) ||
        (target.writer && !valid_entry_binding(*target.writer, target.parcel_descriptor)) ||
        target.operations.empty() || target.operations.size() > 128) return false;
    for (std::size_t index = 0; index < target.operations.size(); ++index) {
        const auto& operation = target.operations[index];
        const bool read = operation.role == CodecOperationRole::read_value;
        if ((!read && operation.role != CodecOperationRole::write_value) ||
            !bounded_name(operation.name) || !bounded_name(operation.descriptor) ||
            wire_value_descriptor(operation.encoding).empty() ||
            operation.value_descriptor != wire_value_descriptor(operation.encoding)) return false;
        const auto descriptor = read ? "()" + std::string(operation.value_descriptor)
                                     : "(" + std::string(operation.value_descriptor) + ")V";
        if (operation.descriptor != descriptor) return false;
        for (std::size_t previous = 0; previous < index; ++previous) {
            const auto& other = target.operations[previous];
            if (operation.role == other.role && operation.name == other.name &&
                operation.descriptor == other.descriptor) return false;
        }
    }
    return true;
}

[[nodiscard]] const std::optional<CodecDexEntryBinding>& target_entry(
    const CodecDexTargetBinding& target, CodecOperationRole role) noexcept {
    return role == CodecOperationRole::read_value ? target.reader : target.writer;
}

[[nodiscard]] bool safe_literal(CodecWireEncoding encoding, std::uint64_t bits) noexcept {
    switch (encoding) {
    case CodecWireEncoding::int32:
    case CodecWireEncoding::float32: return bits <= std::numeric_limits<std::uint32_t>::max();
    case CodecWireEncoding::int64:
    case CodecWireEncoding::float64: return true;
    case CodecWireEncoding::boolean: return bits <= 1;
    case CodecWireEncoding::byte:
        return bits <= static_cast<std::uint32_t>(std::numeric_limits<std::int8_t>::max()) ||
            (bits >= static_cast<std::uint32_t>(std::numeric_limits<std::int8_t>::min()) &&
             bits <= std::numeric_limits<std::uint32_t>::max());
    case CodecWireEncoding::string16: case CodecWireEncoding::string8:
    case CodecWireEncoding::boolean_array: case CodecWireEncoding::byte_array:
    case CodecWireEncoding::char_array: case CodecWireEncoding::int32_array:
    case CodecWireEncoding::int64_array: case CodecWireEncoding::float32_array:
    case CodecWireEncoding::float64_array:
        return bits == 0;
    }
    return false;
}

class RecordBinder final {
public:
    RecordBinder(const CodecSchemaBinding& schema, std::uint32_t type,
                 CodecOperationRole role, const SnapshotMethod& method,
                 const CodecDexSource& source, const CodecDexTargetBinding& target) noexcept
        : schema_(schema), source_(source), target_(target) {
        plan_.schema_id = schema.schema_id;
        plan_.target_id = target.identity;
        plan_.type = type;
        plan_.role = role;
        plan_.method = method;
    }

    [[nodiscard]] std::expected<CodecRecordPlan, CodecBindError> run() noexcept {
        auto valid = validate_schema();
        if (!valid) return std::unexpected(std::move(valid.error()));
        auto bound = bind_method(plan_.method);
        if (!bound) return std::unexpected(std::move(bound.error()));
        for (std::size_t index = 0; index < fields_seen_.size(); ++index) {
            if (!fields_seen_[index]) {
                return fail(CodecBindErrorCode::missing_field(), plan_.method, {},
                            std::string(record().fields[index].name),
                            "Semantic field has no supported Parcel dataflow in the selected DEX method");
            }
        }
        valid = validate_codec_record_plan_with_target(schema_, plan_, target_);
        if (!valid) return std::unexpected(std::move(valid.error()));
        return std::move(plan_);
    }

private:
    [[nodiscard]] const CodecTypeBinding& record() const noexcept { return schema_.types[plan_.type]; }
    [[nodiscard]] bool reading() const noexcept { return plan_.role == CodecOperationRole::read_value; }
    [[nodiscard]] const CodecDexEntryBinding& entry() const noexcept { return *target_entry(target_, plan_.role); }

    [[nodiscard]] std::unexpected<CodecBindError> fail(
        CodecBindErrorCode code, const SnapshotMethod& method,
        std::optional<std::uint32_t> pc, std::string field, std::string message) const noexcept {
        return std::unexpected(CodecBindError{code, method, pc, std::move(field), std::move(message)});
    }

    [[nodiscard]] std::expected<void, CodecBindError> validate_schema() noexcept {
        if (!valid_target_binding(target_) || schema_.platform != target_.platform ||
            !target_entry(target_, plan_.role) || schema_.abi_version != codec_abi_version || !bounded_name(schema_.schema_id) ||
            schema_.types.size() > max_codec_types || plan_.type >= schema_.types.size() ||
            (plan_.role != CodecOperationRole::read_value && plan_.role != CodecOperationRole::write_value) ||
            !source_.find_method || !source_.method_reference || !source_.field_reference) {
            return fail(CodecBindErrorCode::invalid_schema(), plan_.method, {}, {},
                        "Record binding requires a valid schema, value operation and complete DEX source");
        }
        const auto& declared_entry = reading() ? record().reader : record().writer;
        if (record().kind != CodecTypeKind::record || record().framing != CodecRecordFraming::none ||
            record().fields.size() > max_codec_steps ||
            !bounded_name(record().java_descriptor) ||
            record().java_descriptor != plan_.method.owner ||
            declared_entry.name != entry().name || declared_entry.descriptor != entry().descriptor ||
            plan_.method.name != declared_entry.name || plan_.method.descriptor != declared_entry.descriptor) {
            return fail(CodecBindErrorCode::invalid_schema(), plan_.method, {}, {},
                        "Selected method must be an exact instance Parcel reader/writer of the semantic record");
        }
        fields_seen_.resize(record().fields.size());
        for (std::size_t index = 0; index < record().fields.size(); ++index) {
            const auto& field = record().fields[index];
            if (!bounded_name(field.name) || !bounded_name(field.java_descriptor) || field.type >= schema_.types.size() ||
                field.member_index == no_codec_member) {
                return fail(CodecBindErrorCode::invalid_schema(), plan_.method, {}, std::string(field.name),
                            "Semantic field has an invalid name, descriptor, type or member identity");
            }
            for (std::size_t previous = 0; previous < index; ++previous) {
                const auto& other = record().fields[previous];
                if (field.name == other.name || field.member_index == other.member_index) {
                    return fail(CodecBindErrorCode::invalid_schema(), plan_.method, {}, std::string(field.name),
                                "Semantic fields must have distinct Java names and C member identities");
                }
            }
        }
        return {};
    }

    [[nodiscard]] std::expected<std::optional<std::uint32_t>, CodecBindError> semantic_field(
        const SnapshotField& field, const SnapshotMethod& method, std::uint32_t pc) const noexcept {
        if (field.is_static || field.owner != record().java_descriptor) {
            return fail(CodecBindErrorCode::incompatible_field(), method, pc, field.name,
                        "Field owner differs from the explicitly projected Java owner");
        }
        for (std::size_t index = 0; index < record().fields.size(); ++index) {
            const auto& expected = record().fields[index];
            if (expected.name != field.name) continue;
            if (expected.java_descriptor != field.descriptor) {
                return fail(CodecBindErrorCode::incompatible_field(), method, pc, field.name,
                            "Actual DEX field descriptor differs from its semantic projection");
            }
            return static_cast<std::uint32_t>(index);
        }
        return std::optional<std::uint32_t>{};
    }

    [[nodiscard]] std::expected<void, CodecBindError> bind_field(
        CodecWireStep& step, const SnapshotField& field,
        const SnapshotMethod& method, std::uint32_t pc) noexcept {
        if (!step.field.name.empty()) {
            return fail(CodecBindErrorCode::duplicate_field(), method, pc, field.name,
                        "One Parcel result cannot be projected into multiple semantic or vendor fields");
        }
        auto matched = semantic_field(field, method, pc);
        if (!matched) return std::unexpected(std::move(matched.error()));
        step.field = field;
        if (!*matched) {
            if (reading()) return {};
            return fail(CodecBindErrorCode::unproved_write(), method, pc, field.name,
                        "A device-only source field has no proven value for native writes");
        }
        const auto index = **matched;
        const auto& expected = record().fields[index];
        if (fields_seen_[index]) {
            return fail(CodecBindErrorCode::duplicate_field(), method, pc, field.name,
                        "Semantic field participates in multiple Parcel operations");
        }
        if (!compatible_type(schema_, expected.type, step.encoding) ||
            !compatible_java_type(schema_, expected.type, field.descriptor)) {
            return fail(CodecBindErrorCode::incompatible_field(), method, pc, field.name,
                        "Generated C type is incompatible with the actual Java Parcel operation");
        }
        fields_seen_[index] = true;
        step.member_index = expected.member_index;
        step.type = expected.type;
        return {};
    }

    [[nodiscard]] std::expected<void, CodecBindError> bind_method(const SnapshotMethod& key) noexcept {
        if (plan_.source_methods.size() >= max_codec_methods ||
            std::ranges::any_of(active_methods_, [&](const auto& method) noexcept { return same_method(method, key); })) {
            return fail(CodecBindErrorCode::unsupported_flow(), key, {}, {},
                        "Recursive or excessive Parcel helper delegation is unsupported");
        }
        auto loaded = source_.find_method(source_.context, key);
        if (!loaded) return fail(CodecBindErrorCode::unavailable_method(), key, {}, {}, std::move(loaded.error()));
        auto& method = *loaded;
        const auto inputs = entry().input_words;
        if (!same_method(method.key, key) || method.is_static || method.input_words != inputs ||
            method.register_count < method.input_words || method.register_count > max_codec_registers ||
            !source_identity(method.source)) {
            return fail(CodecBindErrorCode::invalid_bytecode(), key, {}, {},
                        "Method identity or instance register metadata is incompatible with the selected operation");
        }
        if (!method.try_regions.empty()) {
            return fail(CodecBindErrorCode::unsupported_flow(), key, {}, {},
                        "Exception-dependent Parcel dataflow is not supported by a linear record plan");
        }
        auto decoded = DecodedDexInstructions::decode(method.bytecode);
        if (!decoded) return fail(CodecBindErrorCode::invalid_bytecode(), key,
                                  decoded.error().dex_pc ? std::optional{static_cast<std::uint32_t>(*decoded.error().dex_pc)} : std::nullopt,
                                  {}, std::string(decoded.error().message()));
        const auto method_index = static_cast<std::uint32_t>(plan_.source_methods.size());
        plan_.source_methods.push_back(key);
        plan_.source_identities.push_back(method.source);
        active_methods_.push_back(key);
        struct ActiveGuard {
            std::vector<SnapshotMethod>& methods;
            ~ActiveGuard() noexcept { methods.pop_back(); }
        } guard{active_methods_};
        std::vector<Value> registers(method.register_count);
        const auto receiver_register = method.register_count - method.input_words;
        registers[receiver_register].kind = ValueKind::receiver;
        registers[receiver_register].descriptor = key.owner;
        registers[receiver_register + entry().parcel_input_word].kind = ValueKind::parcel;
        registers[receiver_register + entry().parcel_input_word].descriptor = target_.parcel_descriptor;
        if (entry().flags_input_word) {
            registers[receiver_register + *entry().flags_input_word].kind = ValueKind::flags;
            registers[receiver_register + *entry().flags_input_word].descriptor = "I";
        }
        std::optional<Value> pending;
        bool returned = false;
        const auto read_register = [&](std::uint32_t index, std::uint32_t pc) noexcept -> std::expected<Value, CodecBindError> {
            if (index >= registers.size() || registers[index].kind == ValueKind::unknown ||
                registers[index].kind == ValueKind::wide_tail ||
                (registers[index].words == 2 && (index + 1 >= registers.size() ||
                 registers[index + 1].kind != ValueKind::wide_tail || registers[index + 1].index != index))) {
                return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, {},
                            "Instruction consumes an unavailable or broken wide register value");
            }
            return registers[index];
        };
        const auto write_register = [&](std::uint32_t index, Value value, std::uint32_t pc) noexcept -> std::expected<void, CodecBindError> {
            if (index >= registers.size() || value.words > registers.size() - index) {
                return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, {}, "Register destination exceeds the method register file");
            }
            for (std::uint32_t part = 0; part < value.words; ++part) {
                auto& old = registers[index + part];
                if (old.kind == ValueKind::wide_tail && old.index < registers.size()) registers[old.index] = {};
                if (old.words == 2 && index + part + 1 < registers.size()) registers[index + part + 1] = {};
                old = {};
            }
            registers[index] = std::move(value);
            if (registers[index].words == 2) {
                registers[index + 1].kind = ValueKind::wide_tail;
                registers[index + 1].index = index;
            }
            return {};
        };
        for (const auto& boundary : decoded->boundaries()) {
            const auto pc = static_cast<std::uint32_t>(boundary.byte_offset / sizeof(std::uint16_t));
            const auto* instruction = decoded->instruction_at(boundary.byte_offset);
            if (!instruction) return fail(CodecBindErrorCode::unsupported_flow(), key, pc, {}, "DEX payload requires unsupported control flow");
            const auto opcode = instruction->Opcode();
            if (returned && opcode != Instruction::NOP) return fail(CodecBindErrorCode::unsupported_flow(), key, pc, {}, "Nonlinear instruction sequence follows a return");
            if (!move_result_opcode(opcode)) pending.reset();
            if (opcode == Instruction::NOP) continue;
            if (opcode == Instruction::RETURN_VOID) { returned = true; continue; }
            if (move_result_opcode(opcode)) {
                if (!pending || (opcode == Instruction::MOVE_RESULT_WIDE) != (pending->words == 2) ||
                    (opcode == Instruction::MOVE_RESULT_OBJECT) != is_reference(pending->descriptor)) {
                    return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, {}, "move-result does not match the immediately preceding Parcel call");
                }
                auto stored = write_register(instruction->VRegA_11x(), std::move(*pending), pc);
                if (!stored) return stored;
                pending.reset();
                continue;
            }
            if (opcode >= Instruction::MOVE && opcode <= Instruction::MOVE_OBJECT_16) {
                std::uint32_t to = 0, from = 0;
                const auto offset = static_cast<unsigned>(opcode) - static_cast<unsigned>(Instruction::MOVE);
                switch (offset % 3u) {
                case 0: to = instruction->VRegA_12x(); from = instruction->VRegB_12x(); break;
                case 1: to = instruction->VRegA_22x(); from = instruction->VRegB_22x(); break;
                default: to = instruction->VRegA_32x(); from = instruction->VRegB_32x(); break;
                }
                auto value = read_register(from, pc);
                if (!value) return std::unexpected(std::move(value.error()));
                if ((offset / 3u == 1u) != (value->words == 2) ||
                    (offset / 3u == 2u) != is_reference(value->descriptor)) {
                    return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, {}, "move category is incompatible with the source value");
                }
                auto stored = write_register(to, std::move(*value), pc);
                if (!stored) return stored;
                continue;
            }
            if (opcode >= Instruction::CONST_4 && opcode <= Instruction::CONST_WIDE_HIGH16) {
                Value value;
                value.kind = ValueKind::literal;
                std::uint32_t target = 0;
                switch (opcode) {
                case Instruction::CONST_4:
                    target = instruction->VRegA_11n(); value.bits = static_cast<std::uint32_t>(instruction->VRegB_11n()); break;
                case Instruction::CONST_16:
                    target = instruction->VRegA_21s(); value.bits = static_cast<std::uint32_t>(instruction->VRegB_21s()); break;
                case Instruction::CONST:
                    target = instruction->VRegA_31i(); value.bits = static_cast<std::uint32_t>(instruction->VRegB_31i()); break;
                case Instruction::CONST_HIGH16:
                    target = instruction->VRegA_21h(); value.bits = static_cast<std::uint32_t>(instruction->VRegB_21h()) << 16; break;
                case Instruction::CONST_WIDE_16:
                    target = instruction->VRegA_21s(); value.bits = static_cast<std::uint64_t>(static_cast<std::int64_t>(instruction->VRegB_21s())); value.words = 2; break;
                case Instruction::CONST_WIDE_32:
                    target = instruction->VRegA_31i(); value.bits = static_cast<std::uint64_t>(static_cast<std::int64_t>(instruction->VRegB_31i())); value.words = 2; break;
                case Instruction::CONST_WIDE:
                    target = instruction->VRegA_51l(); value.bits = instruction->VRegB_51l(); value.words = 2; break;
                case Instruction::CONST_WIDE_HIGH16:
                    target = instruction->VRegA_21h(); value.bits = static_cast<std::uint64_t>(instruction->VRegB_21h()) << 48; value.words = 2; break;
                default: break;
                }
                value.descriptor = value.words == 2 ? "J" : "I";
                auto stored = write_register(target, std::move(value), pc);
                if (!stored) return stored;
                continue;
            }
            if (opcode == Instruction::INT_TO_BYTE || opcode == Instruction::INT_TO_CHAR) {
                auto value = read_register(instruction->VRegB_12x(), pc);
                if (!value) return std::unexpected(std::move(value.error()));
                if (value->words != 1 || value->descriptor != "I" || value->kind != ValueKind::read_value) {
                    return fail(CodecBindErrorCode::unsupported_flow(), key, pc, {}, "Only explicit narrowing of an incoming integer has a supported projection");
                }
                value->descriptor = opcode == Instruction::INT_TO_BYTE ? "B" : "C";
                auto stored = write_register(instruction->VRegA_12x(), std::move(*value), pc);
                if (!stored) return stored;
                continue;
            }
            if (opcode >= Instruction::IGET && opcode <= Instruction::IPUT_SHORT) {
                const bool getting = opcode <= Instruction::IGET_SHORT;
                const auto value_register = instruction->VRegA_22c();
                auto receiver = read_register(instruction->VRegB_22c(), pc);
                if (!receiver) return std::unexpected(std::move(receiver.error()));
                if (receiver->kind != ValueKind::receiver) return fail(CodecBindErrorCode::unsupported_flow(), key, pc, {}, "Field access is not rooted in the projected record receiver");
                auto field = source_.field_reference(source_.context, method.unit, instruction->VRegC_22c());
                if (!field) return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, {}, std::move(field.error()));
                if (!field_opcode_matches(opcode, field->descriptor)) return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, field->name, "DEX field opcode contradicts its resolved descriptor");
                if (getting) {
                    if (reading()) return fail(CodecBindErrorCode::unsupported_flow(), key, pc, field->name, "Reader behavior depends on existing instance state");
                    auto match = semantic_field(*field, key, pc);
                    if (!match) return std::unexpected(std::move(match.error()));
                    Value value;
                    value.kind = ValueKind::field;
                    value.words = value_words(field->descriptor);
                    value.descriptor = field->descriptor;
                    value.field = std::move(*field);
                    auto stored = write_register(value_register, std::move(value), pc);
                    if (!stored) return stored;
                } else {
                    if (!reading()) return fail(CodecBindErrorCode::unsupported_flow(), key, pc, field->name, "Writer mutates instance state");
                    auto value = read_register(value_register, pc);
                    if (!value) return std::unexpected(std::move(value.error()));
                    if (value->kind != ValueKind::read_value || value->descriptor != field->descriptor || value->index >= plan_.steps.size()) {
                        return fail(CodecBindErrorCode::incompatible_field(), key, pc, field->name, "Field assignment is not an unchanged, type-compatible Parcel result");
                    }
                    auto bound = bind_field(plan_.steps[value->index], *field, key, pc);
                    if (!bound) return bound;
                }
                continue;
            }
            if (invoke_opcode(opcode)) {
                const bool ranged = opcode >= Instruction::INVOKE_VIRTUAL_RANGE;
                const auto method_id = ranged ? instruction->VRegB_3rc() : instruction->VRegB_35c();
                std::vector<std::uint32_t> arguments;
                if (ranged) {
                    const auto count = instruction->VRegA_3rc();
                    const auto first = instruction->VRegC_3rc();
                    if (first > registers.size() || count > registers.size() - first) return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, {}, "Invoke range exceeds the method register file");
                    for (std::uint32_t part = 0; part < count; ++part) arguments.push_back(first + part);
                } else {
                    std::array<std::uint32_t, Instruction::kMaxVarArgRegs> values{};
                    const auto count = instruction->GetVarArgs(values.data());
                    arguments.assign(values.begin(), values.begin() + count);
                }
                if (arguments.empty() || (method.output_words && arguments.size() > *method.output_words) ||
                    std::ranges::any_of(arguments, [&](auto value) noexcept { return value >= registers.size(); })) {
                    return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, {}, "Invoke arguments contradict register or outgoing-word metadata");
                }
                auto target = source_.method_reference(source_.context, method.unit, method_id);
                if (!target) return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, {}, std::move(target.error()));
                auto receiver = read_register(arguments.front(), pc);
                if (!receiver) return std::unexpected(std::move(receiver.error()));
                if (target->owner == "Ljava/lang/Object;" && target->name == "<init>" && target->descriptor == "()V" &&
                    key.name == "<init>" && receiver->kind == ValueKind::receiver && arguments.size() == 1 &&
                    (opcode == Instruction::INVOKE_DIRECT || opcode == Instruction::INVOKE_DIRECT_RANGE)) continue;
                if (target->owner == key.owner && target->descriptor == key.descriptor && receiver->kind == ValueKind::receiver &&
                    arguments.size() == inputs && registers[arguments[entry().parcel_input_word]].kind == ValueKind::parcel &&
                    (!entry().flags_input_word || registers[arguments[*entry().flags_input_word]].kind == ValueKind::flags) &&
                    opcode != Instruction::INVOKE_STATIC && opcode != Instruction::INVOKE_STATIC_RANGE) {
                    auto nested = bind_method(*target);
                    if (!nested) return nested;
                    continue;
                }
                const CodecDexOperationBinding* operation = nullptr;
                for (const auto& candidate : target_.operations) {
                    if (candidate.role == plan_.role && target->owner == target_.parcel_descriptor &&
                        target->name == candidate.name && target->descriptor == candidate.descriptor) {
                        operation = &candidate;
                        break;
                    }
                }
                if (!operation || receiver->kind != ValueKind::parcel ||
                    (opcode != Instruction::INVOKE_VIRTUAL && opcode != Instruction::INVOKE_VIRTUAL_RANGE)) {
                    return fail(CodecBindErrorCode::unsupported_flow(), key, pc, {},
                                "Unsupported call in record Parcel dataflow: " + target->owner + "->" + target->name + target->descriptor);
                }
                const auto words = value_words(operation->value_descriptor);
                if (arguments.size() != (reading() ? 1u : 1u + words) ||
                    (!reading() && words == 2 && arguments[2] != arguments[1] + 1)) {
                    return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, {}, "Parcel call has incompatible argument word layout");
                }
                if (plan_.steps.size() >= max_codec_steps) return fail(CodecBindErrorCode::unsupported_flow(), key, pc, {}, "Record exceeds the bounded Parcel operation budget");
                CodecWireStep step;
                step.encoding = operation->encoding;
                step.dex_pc = pc;
                step.source_method = method_index;
                if (reading()) {
                    Value value;
                    value.kind = ValueKind::read_value;
                    value.index = static_cast<std::uint32_t>(plan_.steps.size());
                    value.words = words;
                    value.descriptor = operation->value_descriptor;
                    pending = std::move(value);
                } else {
                    auto value = read_register(arguments[1], pc);
                    if (!value) return std::unexpected(std::move(value.error()));
                    if (value->words != words) return fail(CodecBindErrorCode::invalid_bytecode(), key, pc, {}, "Parcel writer argument has the wrong register width");
                    if (value->kind == ValueKind::field) {
                        const bool integer_widening = operation->value_descriptor == "I" &&
                            (value->descriptor == "B" || value->descriptor == "C");
                        if (value->descriptor != operation->value_descriptor && !integer_widening) {
                            return fail(CodecBindErrorCode::incompatible_field(), key, pc, value->field.name,
                                        "Field value does not match the Parcel writer signature");
                        }
                        auto bound = bind_field(step, value->field, key, pc);
                        if (!bound) return bound;
                    } else if (value->kind == ValueKind::literal &&
                               (!is_reference(operation->value_descriptor) || value->bits == 0) &&
                               (operation->encoding != CodecWireEncoding::boolean || value->bits <= 1)) {
                        step.literal_bits = value->bits;
                    } else {
                        return fail(CodecBindErrorCode::unproved_write(), key, pc, {},
                                    "Writer value is neither a semantic field nor a proven scalar literal");
                    }
                }
                plan_.steps.push_back(std::move(step));
                continue;
            }
            return fail(CodecBindErrorCode::unsupported_flow(), key, pc, {},
                        "Unsupported DEX operation in record dataflow: " + std::string(instruction->Name()));
        }
        if (!returned) return fail(CodecBindErrorCode::invalid_bytecode(), key, {}, {}, "Parcel record method has no terminal void return");
        return {};
    }

    const CodecSchemaBinding& schema_;
    const CodecDexSource& source_;
    const CodecDexTargetBinding& target_;
    CodecRecordPlan plan_;
    std::vector<bool> fields_seen_;
    std::vector<SnapshotMethod> active_methods_;
};

} // namespace

std::expected<void, CodecBindError> validate_codec_record_plan_with_target(
    const CodecSchemaBinding& schema, const CodecRecordPlan& plan,
    const CodecDexTargetBinding& target) noexcept {
    const auto fail = [&](CodecBindErrorCode code, std::string message,
                          const CodecWireStep* step = nullptr) noexcept -> std::expected<void, CodecBindError> {
        const auto& method = step && step->source_method < plan.source_methods.size()
            ? plan.source_methods[step->source_method] : plan.method;
        return std::unexpected(CodecBindError{code, method,
            step ? std::optional{step->dex_pc} : std::nullopt,
            step ? step->field.name : std::string{}, std::move(message)});
    };
    if (!valid_target_binding(target) || schema.platform != target.platform || plan.target_id != target.identity ||
        !target_entry(target, plan.role) || schema.abi_version != codec_abi_version || !bounded_name(schema.schema_id) ||
        schema.types.size() > max_codec_types || plan.schema_id != schema.schema_id ||
        plan.type >= schema.types.size() ||
        (plan.role != CodecOperationRole::read_value && plan.role != CodecOperationRole::write_value))
        return fail(CodecBindErrorCode::invalid_schema(), "Plan has an invalid schema identity, record type or value capability");
    const bool read = plan.role == CodecOperationRole::read_value;
    const auto& record = schema.types[plan.type];
    const auto& entry = *target_entry(target, plan.role);
    const auto& declared_entry = read ? record.reader : record.writer;
    const auto descriptor = entry.descriptor;
    if (record.kind != CodecTypeKind::record || record.framing != CodecRecordFraming::none ||
        plan.framing != record.framing || record.fields.size() > max_codec_steps ||
        !bounded_name(record.java_descriptor) || !record.java_descriptor.starts_with('L') ||
        !record.java_descriptor.ends_with(';') || plan.method.owner != record.java_descriptor ||
        declared_entry.name != entry.name || declared_entry.descriptor != descriptor ||
        plan.method.name != declared_entry.name || plan.method.descriptor != declared_entry.descriptor)
        return fail(CodecBindErrorCode::invalid_schema(), "Plan requires one exact unframed instance reader/writer of the semantic Java record");
    if (plan.steps.size() > max_codec_steps || plan.source_methods.empty() ||
        plan.source_methods.size() > max_codec_methods || plan.source_methods.size() != plan.source_identities.size() ||
        !same_method(plan.method, plan.source_methods.front()))
        return fail(CodecBindErrorCode::invalid_bytecode(), "Plan has invalid bounds or lacks its exact root-method provenance");
    for (std::size_t index = 0; index < plan.source_methods.size(); ++index) {
        const auto& method = plan.source_methods[index];
        if (method.owner != record.java_descriptor || method.descriptor != descriptor ||
            !bounded_name(method.name) || method.name == "<clinit>" || !source_identity(plan.source_identities[index]))
            return fail(CodecBindErrorCode::invalid_bytecode(), "Source method or complete DEX hash provenance is invalid");
        for (std::size_t previous = 0; previous < index; ++previous) {
            if (same_method(method, plan.source_methods[previous]) &&
                plan.source_identities[index] != plan.source_identities[previous])
                return fail(CodecBindErrorCode::invalid_bytecode(), "One source method has conflicting DEX identities");
        }
    }
    for (std::size_t index = 0; index < record.fields.size(); ++index) {
        const auto& field = record.fields[index];
        if (!bounded_name(field.name) || !bounded_name(field.java_descriptor) ||
            field.type >= schema.types.size() || field.member_index == no_codec_member ||
            !compatible_java_type(schema, field.type, field.java_descriptor))
            return fail(CodecBindErrorCode::invalid_schema(), "Semantic field identity or Java backing type is invalid");
        for (std::size_t previous = 0; previous < index; ++previous) {
            if (field.name == record.fields[previous].name || field.member_index == record.fields[previous].member_index)
                return fail(CodecBindErrorCode::invalid_schema(), "Semantic fields have duplicate Java or C member identities");
        }
    }
    std::vector<bool> covered(record.fields.size());
    std::vector<std::optional<std::uint32_t>> previous_pc(plan.source_methods.size());
    for (const auto& step : plan.steps) {
        const auto operation = std::ranges::find_if(target.operations, [&](const auto& candidate) noexcept {
            return candidate.role == plan.role && candidate.encoding == step.encoding;
        });
        if (operation == target.operations.end() || step.source_method >= plan.source_methods.size() ||
            step.dex_pc >= kMaxDexInstructionBytes / sizeof(std::uint16_t))
            return fail(CodecBindErrorCode::invalid_bytecode(), "Wire step has an unsupported encoding or invalid source instruction", &step);
        auto& previous = previous_pc[step.source_method];
        if (previous && step.dex_pc <= *previous)
            return fail(CodecBindErrorCode::invalid_bytecode(), "Wire steps do not preserve their source method's instruction order", &step);
        previous = step.dex_pc;
        const bool has_field = !step.field.name.empty();
        if (has_field) {
            if (!bounded_name(step.field.name) || step.field.is_static || step.field.owner != record.java_descriptor ||
                !wire_field_descriptor(step.encoding, step.field.descriptor))
                return fail(CodecBindErrorCode::incompatible_field(), "Wire field owner, instance identity or Java type differs", &step);
        } else if (step.field.is_static || !step.field.owner.empty() || !step.field.descriptor.empty()) {
            return fail(CodecBindErrorCode::incompatible_field(), "Wire field identity is incomplete", &step);
        }
        if (step.member_index == no_codec_member) {
            if (step.type != no_codec_type || (has_field &&
                std::ranges::find(record.fields, step.field.name, &CodecFieldBinding::name) != record.fields.end()))
                return fail(CodecBindErrorCode::incompatible_field(), "Discarded wire value aliases a requested semantic member", &step);
            if (read) {
                if (step.literal_bits)
                    return fail(CodecBindErrorCode::invalid_bytecode(), "A read cannot invent a literal writer value", &step);
            } else if (has_field || !step.literal_bits || !safe_literal(step.encoding, *step.literal_bits)) {
                return fail(CodecBindErrorCode::unproved_write(), "Unbound writer requires a canonical proven literal; reference literals must be null", &step);
            }
            continue;
        }
        const auto field = std::ranges::find(record.fields, step.member_index, &CodecFieldBinding::member_index);
        if (field == record.fields.end() || !has_field || step.literal_bits || step.type != field->type ||
            step.field.name != field->name || step.field.descriptor != field->java_descriptor ||
            !compatible_type(schema, field->type, step.encoding))
            return fail(CodecBindErrorCode::incompatible_field(), "Wire encoding or field mapping is incompatible with the exact semantic member", &step);
        const auto index = static_cast<std::size_t>(field - record.fields.begin());
        if (covered[index]) return fail(CodecBindErrorCode::duplicate_field(), "Plan binds one semantic member more than once", &step);
        covered[index] = true;
    }
    if (!std::ranges::all_of(covered, [](bool value) noexcept { return value; }))
        return fail(CodecBindErrorCode::missing_field(), "Plan omits a required semantic field");
    return {};
}

std::expected<CodecRecordPlan, CodecBindError> bind_codec_record_with_target(
    const CodecSchemaBinding& schema, std::uint32_t type,
    CodecOperationRole role, const SnapshotMethod& method,
    const CodecDexSource& source, const CodecDexTargetBinding& target) noexcept {
    return RecordBinder{schema, type, role, method, source, target}.run();
}

std::expected<CodecRecordPlan, CodecBindError> bind_codec_record_with_target(
    const CodecSchemaBinding& schema, std::uint32_t type,
    CodecOperationRole role, const SnapshotMethod& method, DexCatalog& catalog,
    const CodecDexTargetBinding& target) noexcept {
    const CodecDexSource source{
        &catalog,
        [](void* context, const SnapshotMethod& key) noexcept { return static_cast<DexCatalog*>(context)->find_method(key); },
        [](void* context, std::uint32_t unit, std::uint32_t index) noexcept { return static_cast<DexCatalog*>(context)->method_reference(unit, index); },
        [](void* context, std::uint32_t unit, std::uint32_t index) noexcept { return static_cast<DexCatalog*>(context)->field_reference(unit, index); },
    };
    return bind_codec_record_with_target(schema, type, role, method, source, target);
}

} // namespace backend::common::os::detail
