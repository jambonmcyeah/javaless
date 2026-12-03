#include "common/parcel_program.h"

#include <algorithm>
#include <array>
#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>

namespace execapp::parcel_program {
namespace {

constexpr std::array<uint8_t, 8> kMagic = {'P', 'A', 'R', 'C', 'E', 'L', 'P', 0};
constexpr uint32_t kVersion = 1;
constexpr size_t kHeaderSize = 32;
constexpr size_t kInstructionSize = 36;
constexpr uint32_t kHardMaxSteps = 1024 * 1024;
constexpr uint32_t kHardMaxElements = 65536;
constexpr uint32_t kHardMaxFieldBytes = 16 * 1024 * 1024;
constexpr int32_t kMaxParcelBytes = 16 * 1024 * 1024;

bool Fail(std::string* error, const std::string& message) {
  if (error) *error = message;
  return false;
}

bool ValidName(const std::string& name, bool allow_empty) {
  if ((!allow_empty && name.empty()) || name.size() > kMaxNameBytes) return false;
  // Labels may contain UTF-8 Java identifiers, but never control characters,
  // malformed UTF-8, overlong encodings, surrogate code points, or NULs.
  for (size_t i = 0; i < name.size();) {
    const uint8_t first = static_cast<uint8_t>(name[i++]);
    uint32_t code = first;
    unsigned extra = 0;
    uint32_t minimum = 0;
    if (first >= 0xc2 && first <= 0xdf) { code &= 0x1f; extra = 1; minimum = 0x80; }
    else if (first >= 0xe0 && first <= 0xef) { code &= 0x0f; extra = 2; minimum = 0x800; }
    else if (first >= 0xf0 && first <= 0xf4) { code &= 0x07; extra = 3; minimum = 0x10000; }
    else if (first >= 0x80) return false;
    if (extra > name.size() - i) return false;
    for (unsigned j = 0; j < extra; ++j) {
      const uint8_t next = static_cast<uint8_t>(name[i++]);
      if ((next & 0xc0) != 0x80) return false;
      code = (code << 6) | (next & 0x3f);
    }
    if ((extra && code < minimum) || code > 0x10ffff ||
        (code >= 0xd800 && code <= 0xdfff) || code < 0x20 ||
        (code >= 0x7f && code <= 0x9f)) return false;
  }
  return true;
}

enum Operand : uint32_t { Dst = 1, Src = 2, Rhs = 4, Immediate = 8, Target = 16 };

bool Describe(Op op, uint32_t* operands, uint32_t* flags) {
  *flags = 0;
  switch (op) {
    case Op::Const: *operands = Dst | Immediate; return true;
    case Op::Move: case Op::ArrayLength: *operands = Dst | Src; return true;
    case Op::AddImm: case Op::AndImm: case Op::OrImm: case Op::XorImm:
      *operands = Dst | Src | Immediate; return true;
    case Op::Add: case Op::Sub: *operands = Dst | Src | Rhs; return true;
    case Op::Jump: *operands = Target; return true;
    case Op::Eq: case Op::Ne: case Op::Lt: case Op::Ge: case Op::Gt: case Op::Le:
      *operands = Src | Rhs | Target; return true;
    case Op::Bundle: *operands = Dst; *flags = kBundleHasIntent; return true;
    case Op::ReadRect: *operands = Dst; *flags = kCaptureRect; return true;
    case Op::ReadI32: case Op::ReadI64: case Op::ReadBoolean:
    case Op::ReadString8: case Op::ReadString16:
    case Op::ReadString8Array: case Op::ReadString16Array:
    case Op::ReadIntArray: case Op::ReadLongArray: case Op::ReadByteArray:
    case Op::PlainCharSequence: case Op::EmptyList: case Op::NullableBoolean:
    case Op::String16Set:
      *operands = Dst; return true;
    case Op::Halt: *operands = 0; return true;
  }
  return false;
}

bool IsBranch(Op op) {
  return op == Op::Eq || op == Op::Ne || op == Op::Lt || op == Op::Ge ||
         op == Op::Gt || op == Op::Le;
}

void Put32(std::vector<uint8_t>& bytes, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) bytes.push_back(static_cast<uint8_t>(value >> (i * 8)));
}

void Put64(std::vector<uint8_t>& bytes, uint64_t value) {
  for (unsigned i = 0; i < 8; ++i) bytes.push_back(static_cast<uint8_t>(value >> (i * 8)));
}

class Decoder {
 public:
  Decoder(const uint8_t* bytes, size_t size) : bytes_(bytes), size_(size) {}
  uint32_t u32() {
    require(4);
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= uint32_t{bytes_[position_++]} << (8 * i);
    return value;
  }
  int64_t i64() {
    require(8);
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= uint64_t{bytes_[position_++]} << (8 * i);
    return value <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max())
        ? static_cast<int64_t>(value) : -1 - static_cast<int64_t>(~value);
  }
  std::string name(uint32_t count) {
    if (count > kMaxNameBytes) throw std::runtime_error("program label exceeds its limit");
    require(count);
    std::string result(reinterpret_cast<const char*>(bytes_ + position_), count);
    position_ += count;
    return result;
  }
  size_t remaining() const { return size_ - position_; }

 private:
  void require(size_t count) const {
    if (count > remaining()) throw std::runtime_error("truncated parcel program");
  }
  const uint8_t* bytes_;
  size_t size_;
  size_t position_ = 0;
};

using parcel_wire::Number;
using parcel_wire::Object;
using parcel_wire::Read32;
using parcel_wire::Read64;
using parcel_wire::Boolean;
using parcel_wire::Count;
using parcel_wire::String;
using parcel_wire::Strings;
using parcel_wire::PrimitiveArray;
using parcel_wire::Bundle;

int64_t Signed32(uint32_t value) noexcept {
  return value <= 0x7fffffffU ? static_cast<int64_t>(value)
                            : static_cast<int64_t>(value) - 0x100000000LL;
}

bool ValidLimits(const Limits& limits) noexcept {
  return limits.max_steps > 0 && limits.max_steps <= kHardMaxSteps &&
         limits.max_array_elements <= kHardMaxElements &&
         limits.max_string_units <= kHardMaxFieldBytes &&
         limits.max_blob_bytes <= kHardMaxFieldBytes;
}

}  // namespace

bool ValidateProgram(const Program& program, std::string* error) {
  if (!ValidName(program.name, false)) return Fail(error, "invalid parcel program name");
  if (program.register_count > kMaxRegisters) return Fail(error, "too many parcel program registers");
  if (program.instructions.empty() || program.instructions.size() > kMaxInstructions)
    return Fail(error, "invalid parcel program instruction count");
  uint64_t encoded_size = kHeaderSize + program.name.size();
  for (size_t pc = 0; pc < program.instructions.size(); ++pc) {
    const auto& instruction = program.instructions[pc];
    const std::string where = " at instruction " + std::to_string(pc);
    uint32_t operands = 0, flags = 0;
    if (!Describe(instruction.op, &operands, &flags)) return Fail(error, "unknown program opcode" + where);
    if (!ValidName(instruction.field, true)) return Fail(error, "invalid program field name" + where);
    if (instruction.flags & ~flags) return Fail(error, "unsupported program flags" + where);
    for (const auto& operand : {std::pair<uint32_t, uint32_t>{Dst, instruction.dst},
                               {Src, instruction.src}, {Rhs, instruction.rhs}}) {
      if ((operands & operand.first) ? operand.second >= program.register_count : operand.second != 0)
        return Fail(error, "invalid or unused program register operand" + where);
    }
    if (!(operands & Immediate) && instruction.immediate != 0)
      return Fail(error, "nonzero unused program immediate" + where);
    if (!(operands & Target) && instruction.target != 0)
      return Fail(error, "nonzero unused program jump target" + where);
    if ((operands & Target) && instruction.target >= program.instructions.size())
      return Fail(error, "program jump target is out of range" + where);
    if (instruction.op != Op::Halt && instruction.op != Op::Jump &&
        pc + 1 == program.instructions.size())
      return Fail(error, "program falls past its final instruction" + where);
    if (instruction.op == Op::AddImm &&
        (instruction.immediate < std::numeric_limits<int32_t>::min() ||
         instruction.immediate > std::numeric_limits<int32_t>::max()))
      return Fail(error, "program add immediate is outside int32" + where);
    if ((instruction.op == Op::AndImm || instruction.op == Op::OrImm || instruction.op == Op::XorImm) &&
        (instruction.immediate < std::numeric_limits<int32_t>::min() ||
         instruction.immediate > std::numeric_limits<uint32_t>::max()))
      return Fail(error, "program bitwise immediate is outside 32 bits" + where);
    encoded_size += kInstructionSize + instruction.field.size();
    if (encoded_size > kMaxEncodedBytes) return Fail(error, "encoded parcel program exceeds its limit");
  }
  std::vector<bool> visited(program.instructions.size());
  std::vector<size_t> work{0};
  bool halt_reachable = false;
  while (!work.empty()) {
    const size_t pc = work.back();
    work.pop_back();
    if (visited[pc]) continue;
    visited[pc] = true;
    const auto& instruction = program.instructions[pc];
    if (instruction.op == Op::Halt) { halt_reachable = true; continue; }
    if (instruction.op == Op::Jump || IsBranch(instruction.op)) work.push_back(instruction.target);
    if (instruction.op != Op::Jump) work.push_back(pc + 1);
  }
  if (!halt_reachable) return Fail(error, "parcel program has no reachable Halt");
  if (error) error->clear();
  return true;
}

bool EncodeProgram(const Program& program, std::vector<uint8_t>* bytes, std::string* error) {
  if (!bytes) return Fail(error, "null encoded program output");
  if (!ValidateProgram(program, error)) return false;
  size_t size = kHeaderSize + program.name.size();
  for (const auto& instruction : program.instructions) size += kInstructionSize + instruction.field.size();
  std::vector<uint8_t> encoded;
  encoded.reserve(size);
  encoded.insert(encoded.end(), kMagic.begin(), kMagic.end());
  Put32(encoded, kVersion);
  Put32(encoded, static_cast<uint32_t>(size));
  Put32(encoded, program.register_count);
  Put32(encoded, static_cast<uint32_t>(program.instructions.size()));
  Put32(encoded, static_cast<uint32_t>(program.name.size()));
  Put32(encoded, 0);
  encoded.insert(encoded.end(), program.name.begin(), program.name.end());
  for (const auto& instruction : program.instructions) {
    Put32(encoded, static_cast<uint32_t>(instruction.op));
    Put32(encoded, instruction.dst);
    Put32(encoded, instruction.src);
    Put32(encoded, instruction.rhs);
    Put64(encoded, static_cast<uint64_t>(instruction.immediate));
    Put32(encoded, instruction.target);
    Put32(encoded, instruction.flags);
    Put32(encoded, static_cast<uint32_t>(instruction.field.size()));
    encoded.insert(encoded.end(), instruction.field.begin(), instruction.field.end());
  }
  *bytes = std::move(encoded);
  return true;
}

bool DecodeProgram(const uint8_t* bytes, size_t size, Program* program, std::string* error) {
  if (!program) return Fail(error, "null decoded program output");
  if (!bytes || size < kHeaderSize || size > kMaxEncodedBytes)
    return Fail(error, "invalid encoded parcel program size");
  if (!std::equal(kMagic.begin(), kMagic.end(), bytes)) return Fail(error, "parcel program magic mismatch");
  try {
    Decoder decoder(bytes + kMagic.size(), size - kMagic.size());
    if (decoder.u32() != kVersion) return Fail(error, "unsupported parcel program version");
    if (decoder.u32() != size) return Fail(error, "parcel program encoded size mismatch");
    Program parsed;
    parsed.register_count = decoder.u32();
    const uint32_t instructions = decoder.u32();
    const uint32_t name_size = decoder.u32();
    if (decoder.u32() != 0) return Fail(error, "nonzero reserved program header");
    if (instructions == 0 || instructions > kMaxInstructions || parsed.register_count > kMaxRegisters)
      return Fail(error, "invalid encoded program counts");
    parsed.name = decoder.name(name_size);
    if (uint64_t{instructions} * kInstructionSize > decoder.remaining())
      return Fail(error, "truncated parcel program instructions");
    parsed.instructions.reserve(instructions);
    for (uint32_t i = 0; i < instructions; ++i) {
      Instruction instruction;
      instruction.op = static_cast<Op>(decoder.u32());
      instruction.dst = decoder.u32();
      instruction.src = decoder.u32();
      instruction.rhs = decoder.u32();
      instruction.immediate = decoder.i64();
      instruction.target = decoder.u32();
      instruction.flags = decoder.u32();
      instruction.field = decoder.name(decoder.u32());
      parsed.instructions.push_back(std::move(instruction));
    }
    if (decoder.remaining() != 0) return Fail(error, "trailing bytes after parcel program");
    if (!ValidateProgram(parsed, error)) return false;
    *program = std::move(parsed);
    return true;
  } catch (const std::exception& exception) {
    return Fail(error, exception.what());
  }
}

Result RunProgram(const Program& program, Reader& reader, const Limits& limits) noexcept {
  using parcel_wire::Error;
  using parcel_wire::ReadResult;
  Result result;
  std::string validation;
  if (!ValidateProgram(program, &validation)) {
    result.error = "invalid parcel program: " + validation;
    return result;
  }
  if (!ValidLimits(limits)) { result.error = "invalid parcel program execution limits"; return result; }
  const int32_t start = reader.position();
  result.registers.resize(program.register_count);
  size_t pc = 0;
  std::string fallback_field;
  std::string_view field = program.name;
  int32_t field_start = start;

  const auto fail = [&](const Error& error) noexcept {
    std::string failed_field(field);
    int32_t failed_start = field_start;
    if (error.element_index >= 0) {
      failed_field += "[" + std::to_string(error.element_index) + "]";
      failed_start = error.element_start;
    }
    result.error = parcel_wire::DescribeError(error) + " [program=" + program.name +
        " instruction=" + std::to_string(pc) + " field=" + failed_field +
        " field_start=" + std::to_string(failed_start) +
        " at Parcel byte " + std::to_string(reader.position()) + "]";
    result.consumed_bytes = reader.position() - start;
  };
  if (start < 0 || reader.size() < start || reader.size() > kMaxParcelBytes) {
    fail(Error{.message = "invalid or oversized input Parcel"});
    return result;
  }

  const auto get = [&](uint32_t reg) noexcept -> ReadResult<const Value*> {
    const auto& value = result.registers[reg];
    if (!value.initialized)
      return std::unexpected(Error{.message = "read of uninitialized program register", .value = reg});
    return &value;
  };
  const auto number = [&](uint32_t reg) noexcept -> ReadResult<int64_t> {
    const auto value = get(reg);
    if (!value) return std::unexpected(value.error());
    if ((*value)->is_object)
      return std::unexpected(Error{.message = "numeric program operation on an object"});
    return (*value)->number;
  };
  const auto read_value = [&](const Instruction& instruction) noexcept -> ReadResult<Value> {
    switch (instruction.op) {
      case Op::ReadI32: return Read32(reader).transform(Number);
      case Op::ReadI64: return Read64(reader).transform(Number);
      case Op::ReadBoolean:
        return Boolean(reader).transform([](bool value) noexcept { return Number(value ? 1 : 0); });
      case Op::ReadString8: return String(reader, 1, limits);
      case Op::ReadString16: return String(reader, 2, limits);
      case Op::ReadString8Array: return Strings(reader, 1, limits, false);
      case Op::ReadString16Array: return Strings(reader, 2, limits, false);
      case Op::String16Set: return Strings(reader, 2, limits, true);
      case Op::ReadIntArray: return PrimitiveArray(reader, 4, limits.max_array_elements);
      case Op::ReadLongArray: return PrimitiveArray(reader, 8, limits.max_array_elements);
      case Op::ReadByteArray: return PrimitiveArray(reader, 1, limits.max_blob_bytes);
      case Op::Bundle: return Bundle(reader, instruction.flags, limits);
      case Op::PlainCharSequence: return parcel_wire::PlainCharSequence(reader, limits);
      case Op::EmptyList: return parcel_wire::EmptyList(reader, limits);
      case Op::NullableBoolean: return parcel_wire::NullableBoolean(reader);
      case Op::ReadRect: {
        const auto rect = parcel_wire::Rectangle(reader);
        if (!rect) return std::unexpected(rect.error());
        if (instruction.flags & kCaptureRect) {
          if (result.has_bounds)
            return std::unexpected(Error{.message = "reader captured window bounds more than once"});
          result.bounds = *rect;
          result.has_bounds = true;
        }
        return Object(true);
      }
      default: return std::unexpected(Error{.message = "unsupported program read operation"});
    }
  };

  while (true) {
    const auto& instruction = program.instructions[pc];
    if (instruction.field.empty()) {
      fallback_field = program.name + ".instruction[" + std::to_string(pc) + "]";
      field = fallback_field;
    } else {
      field = instruction.field;
    }
    field_start = reader.position();
    if (result.steps >= limits.max_steps) {
      fail(Error{.message = "parcel program step limit exceeded"});
      return result;
    }
    ++result.steps;
    if (instruction.op == Op::Halt) {
      result.complete = true;
      result.consumed_bytes = reader.position() - start;
      return result;
    }
    size_t next = pc + 1;
    const auto execute = [&]() noexcept -> ReadResult<void> {
      switch (instruction.op) {
        case Op::Const:
          result.registers[instruction.dst] = Number(instruction.immediate);
          return {};
        case Op::Move: {
          const auto value = get(instruction.src);
          if (!value) return std::unexpected(value.error());
          result.registers[instruction.dst] = **value;
          return {};
        }
        case Op::AddImm: case Op::AndImm: case Op::OrImm: case Op::XorImm: {
          const auto left = number(instruction.src);
          if (!left) return std::unexpected(left.error());
          uint32_t value = static_cast<uint32_t>(*left);
          const auto immediate = static_cast<uint32_t>(instruction.immediate);
          switch (instruction.op) {
            case Op::AddImm: value += immediate; break;
            case Op::AndImm: value &= immediate; break;
            case Op::OrImm: value |= immediate; break;
            case Op::XorImm: value ^= immediate; break;
            default: break;
          }
          result.registers[instruction.dst] = Number(Signed32(value));
          return {};
        }
        case Op::Add: case Op::Sub: {
          const auto left = number(instruction.src);
          if (!left) return std::unexpected(left.error());
          const auto right = number(instruction.rhs);
          if (!right) return std::unexpected(right.error());
          const auto lhs = static_cast<uint32_t>(*left);
          const auto rhs = static_cast<uint32_t>(*right);
          result.registers[instruction.dst] =
              Number(Signed32(instruction.op == Op::Add ? lhs + rhs : lhs - rhs));
          return {};
        }
        case Op::ArrayLength: {
          const auto value = get(instruction.src);
          if (!value) return std::unexpected(value.error());
          if (!(*value)->is_object || (*value)->number == 0 || (*value)->length < 0)
            return std::unexpected(Error{.message = "array length requested for null or lengthless object"});
          result.registers[instruction.dst] = Number((*value)->length);
          return {};
        }
        case Op::Jump:
          next = instruction.target;
          return {};
        case Op::Eq: case Op::Ne: case Op::Lt: case Op::Ge: case Op::Gt: case Op::Le: {
          const auto left = get(instruction.src);
          if (!left) return std::unexpected(left.error());
          const auto right = get(instruction.rhs);
          if (!right) return std::unexpected(right.error());
          if ((*left)->is_object || (*right)->is_object) {
            if ((instruction.op != Op::Eq && instruction.op != Op::Ne) ||
                ((*left)->number != 0 && (*right)->number != 0))
              return std::unexpected(Error{.message = "unsupported program object comparison"});
          }
          bool take = false;
          switch (instruction.op) {
            case Op::Eq: take = (*left)->number == (*right)->number; break;
            case Op::Ne: take = (*left)->number != (*right)->number; break;
            case Op::Lt: take = (*left)->number < (*right)->number; break;
            case Op::Ge: take = (*left)->number >= (*right)->number; break;
            case Op::Gt: take = (*left)->number > (*right)->number; break;
            case Op::Le: take = (*left)->number <= (*right)->number; break;
            default: break;
          }
          if (take) next = instruction.target;
          return {};
        }
        default: {
          const auto value = read_value(instruction);
          if (!value) return std::unexpected(value.error());
          result.registers[instruction.dst] = *value;
          return {};
        }
      }
    };
    if (const auto executed = execute(); !executed) {
      fail(executed.error());
      return result;
    }
    pc = next;
  }
}

}  // namespace execapp::parcel_program
