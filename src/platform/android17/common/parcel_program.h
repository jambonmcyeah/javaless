#pragma once

#include "common/parcel_wire.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace execapp::parcel_program {

inline constexpr uint32_t kMaxRegisters = 4096;
inline constexpr uint32_t kMaxInstructions = 8192;
inline constexpr size_t kMaxEncodedBytes = 1024 * 1024;
inline constexpr size_t kMaxNameBytes = 256;

enum class Op : uint32_t {
  Const = 1, Move, AddImm, AndImm, Add, Sub, OrImm, XorImm,
  ArrayLength,
  Jump, Eq, Ne, Lt, Ge, Gt, Le,
  ReadI32, ReadI64, ReadBoolean,
  ReadString8, ReadString16, ReadString8Array, ReadString16Array,
  ReadIntArray, ReadLongArray, ReadByteArray,
  Bundle, PlainCharSequence, EmptyList, NullableBoolean, String16Set,
  ReadRect,
  Halt,
};

// All indexes are program-local. Branches compare src/rhs and use target on
// success, otherwise advance. Arithmetic is Dalvik-style 32-bit wraparound.
// Const/Move retain 64-bit numbers; every read writes dst. Object-valued reads
// use number=0 for null and number=1 for non-null, with length when available.
// Unused operands must be zero in encoded programs.
struct Instruction {
  Op op = Op::Halt;
  uint32_t dst = 0;
  uint32_t src = 0;
  uint32_t rhs = 0;
  int64_t immediate = 0;
  uint32_t target = 0;
  uint32_t flags = 0;
  std::string field;
};

// Bundle: a nonempty framed map is followed by the BaseBundle Boolean.
inline constexpr uint32_t kBundleHasIntent = 1;
// ReadRect: retain the consumed Rect in the execution Result.
inline constexpr uint32_t kCaptureRect = 1;

struct Program {
  std::string name;
  uint32_t register_count = 0;
  std::vector<Instruction> instructions;
};

using parcel_wire::Value;
using parcel_wire::Rect;
using parcel_wire::Reader;
using parcel_wire::Limits;

struct Result {
  bool complete = false;
  std::string error;
  uint32_t steps = 0;
  int32_t consumed_bytes = 0;
  bool has_bounds = false;
  Rect bounds{};
  std::vector<Value> registers;
};

bool ValidateProgram(const Program& program, std::string* error);
bool EncodeProgram(const Program& program, std::vector<uint8_t>* bytes,
                   std::string* error);
bool DecodeProgram(const uint8_t* bytes, size_t size, Program* program,
                   std::string* error);
inline bool DecodeProgram(const std::vector<uint8_t>& bytes, Program* program,
                          std::string* error) {
  return DecodeProgram(bytes.data(), bytes.size(), program, error);
}

// On failure, retain no reader-owned object. The cursor stays at the point of
// failure for diagnostics; the caller owns restoration of its entry position.
// Expected operational failures populate Result. Unexpected allocation/library
// exceptions terminate at this boundary.
Result RunProgram(const Program& program, Reader& reader,
                  const Limits& limits = {}) noexcept;

}  // namespace execapp::parcel_program
