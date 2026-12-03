#include "common/parcel_program.h"
#include "parcel_fixture.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace pp = execapp::parcel_program;

namespace {
int checks = 0;
int failures = 0;

void Check(bool condition, const std::string& description) {
  ++checks;
  if (!condition) { ++failures; std::cerr << "FAIL: " << description << '\n'; }
}

void Word(std::vector<uint8_t>& bytes, int32_t value) {
  for (unsigned i = 0; i < 4; ++i)
    bytes.push_back(static_cast<uint8_t>(static_cast<uint32_t>(value) >> (8 * i)));
}

void Long(std::vector<uint8_t>& bytes, int64_t value) {
  for (unsigned i = 0; i < 8; ++i)
    bytes.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (8 * i)));
}

void String8(std::vector<uint8_t>& bytes, const std::string& value) {
  Word(bytes, static_cast<int32_t>(value.size()));
  bytes.insert(bytes.end(), value.begin(), value.end());
  bytes.push_back(0);
  while (bytes.size() % 4) bytes.push_back(0);
}

void String16(std::vector<uint8_t>& bytes, const std::string& value) {
  Word(bytes, static_cast<int32_t>(value.size()));
  for (char character : value) { bytes.push_back(static_cast<uint8_t>(character)); bytes.push_back(0); }
  bytes.push_back(0); bytes.push_back(0);
  while (bytes.size() % 4) bytes.push_back(0);
}

void Patch32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) bytes.at(offset + i) = static_cast<uint8_t>(value >> (8 * i));
}

pp::Instruction Ins(pp::Op op, uint32_t dst = 0, uint32_t src = 0, uint32_t rhs = 0,
                    int64_t immediate = 0, uint32_t target = 0,
                    const std::string& field = {}) {
  pp::Instruction instruction;
  instruction.op = op; instruction.dst = dst; instruction.src = src; instruction.rhs = rhs;
  instruction.immediate = immediate; instruction.target = target; instruction.field = field;
  return instruction;
}

pp::Program Single(pp::Op op, const std::string& field = "Sample.value") {
  return pp::Program{"Sample", 1, {Ins(op, 0, 0, 0, 0, 0, field), Ins(pp::Op::Halt)}};
}

void TestConditionalReadsAndLoop() noexcept {
  pp::Program uuid{"Discovered.Reader", 5, {
      Ins(pp::Op::Const, 0), Ins(pp::Op::ReadI32, 1, 0, 0, 0, 0, "Sample.uuid.present"),
      Ins(pp::Op::Eq, 0, 1, 0, 0, 5),
      Ins(pp::Op::ReadI64, 2, 0, 0, 0, 0, "Sample.uuid.high"),
      Ins(pp::Op::ReadI64, 3, 0, 0, 0, 0, "Sample.uuid.low"),
      Ins(pp::Op::ReadI32, 4, 0, 0, 0, 0, "Sample.extraScalar"), Ins(pp::Op::Halt)}};
  for (bool present : {false, true}) {
    std::vector<uint8_t> bytes;
    Word(bytes, present ? 1 : 0);
    if (present) { Long(bytes, std::numeric_limits<int64_t>::min()); Long(bytes, 12345678901234LL); }
    Word(bytes, -73);
    execapp::test::ParcelFixture reader_fixture(bytes);
    auto reader = reader_fixture.reader();
    const auto result = pp::RunProgram(uuid, reader);
    Check(result.complete, "UUID conditional parses presence=" + std::to_string(present));
    Check(result.consumed_bytes == static_cast<int32_t>(bytes.size()), "UUID cursor consumption");
    Check(result.registers[4].number == -73, "discovered field after UUID");
    if (present) {
      Check(result.registers[2].number == std::numeric_limits<int64_t>::min(), "wide minimum preserved");
      Check(result.registers[3].number == 12345678901234LL, "wide value preserved");
    }
  }

  pp::Program pairs{"Counted.Pairs", 4, {
      Ins(pp::Op::ReadI32, 0), Ins(pp::Op::Const, 1),
      Ins(pp::Op::Ge, 0, 1, 0, 0, 7),
      Ins(pp::Op::ReadString16, 2, 0, 0, 0, 0, "Pairs.key"),
      Ins(pp::Op::ReadString16, 3, 0, 0, 0, 0, "Pairs.value"),
      Ins(pp::Op::AddImm, 1, 1, 0, 1), Ins(pp::Op::Jump, 0, 0, 0, 0, 2),
      Ins(pp::Op::Halt)}};
  for (int count : {0, 3}) {
    std::vector<uint8_t> bytes;
    Word(bytes, count);
    for (int i = 0; i < count; ++i) { String16(bytes, "key" + std::to_string(i)); String16(bytes, "value"); }
    execapp::test::ParcelFixture reader_fixture(bytes);
    auto reader = reader_fixture.reader();
    const auto result = pp::RunProgram(pairs, reader);
    Check(result.complete, "counted String16-pair loop");
    Check(result.registers[1].number == count, "loop counter equals input count");
    Check(reader.position() == reader.size(), "pair loop exactly consumes payload");
  }
}

void TestScalarsArithmeticAndBranches() noexcept {
  pp::Program program{"Arithmetic", 9, {
      Ins(pp::Op::Const, 0, 0, 0, 0x7fffffff), Ins(pp::Op::AddImm, 1, 0, 0, 1),
      Ins(pp::Op::AndImm, 2, 1, 0, 0xffffffffLL), Ins(pp::Op::OrImm, 3, 2, 0, 7),
      Ins(pp::Op::XorImm, 4, 3, 0, 7), Ins(pp::Op::Const, 5, 0, 0, 1),
      Ins(pp::Op::Add, 6, 0, 5), Ins(pp::Op::Sub, 7, 1, 5),
      Ins(pp::Op::Move, 8, 7), Ins(pp::Op::Halt)}};
  execapp::test::ParcelFixture empty_fixture({});
  auto empty = empty_fixture.reader();
  const auto result = pp::RunProgram(program, empty);
  Check(result.complete, "arithmetic program completes");
  Check(result.registers[1].number == std::numeric_limits<int32_t>::min(), "AddImm wraps at int32");
  Check(result.registers[2].number == std::numeric_limits<int32_t>::min(), "AndImm full mask");
  Check(result.registers[3].number == int64_t{std::numeric_limits<int32_t>::min()} + 7, "OrImm low bits");
  Check(result.registers[4].number == std::numeric_limits<int32_t>::min(), "XorImm low bits");
  Check(result.registers[6].number == std::numeric_limits<int32_t>::min(), "Add wraps");
  Check(result.registers[8].number == std::numeric_limits<int32_t>::max(), "Sub wraps and Move copies");

  for (pp::Op branch : {pp::Op::Eq, pp::Op::Ne, pp::Op::Lt, pp::Op::Ge, pp::Op::Gt, pp::Op::Le}) {
    for (int64_t lhs : {-1, 0, 1}) {
      const bool expected = branch == pp::Op::Eq ? lhs == 0 : branch == pp::Op::Ne ? lhs != 0 :
          branch == pp::Op::Lt ? lhs < 0 : branch == pp::Op::Ge ? lhs >= 0 :
          branch == pp::Op::Gt ? lhs > 0 : lhs <= 0;
      pp::Program test{"Branch", 3, {
          Ins(pp::Op::Const, 0, 0, 0, lhs), Ins(pp::Op::Const, 1), Ins(pp::Op::Const, 2),
          Ins(branch, 0, 0, 1, 0, 6), Ins(pp::Op::Const, 2, 0, 0, 17),
          Ins(pp::Op::Jump, 0, 0, 0, 0, 7), Ins(pp::Op::Const, 2, 0, 0, 99), Ins(pp::Op::Halt)}};
      execapp::test::ParcelFixture reader_fixture({});
      auto reader = reader_fixture.reader();
      const auto branch_result = pp::RunProgram(test, reader);
      Check(branch_result.complete && branch_result.registers[2].number == (expected ? 99 : 17),
            "comparison branch uses signed values");
    }
  }
}

void TestStringsAndContainers() noexcept {
  pp::Program program{"Containers", 10, {
      Ins(pp::Op::ReadString8, 0), Ins(pp::Op::ReadString16, 1),
      Ins(pp::Op::ReadString8Array, 2), Ins(pp::Op::ReadString16Array, 3),
      Ins(pp::Op::ReadIntArray, 4), Ins(pp::Op::ReadLongArray, 5),
      Ins(pp::Op::ReadByteArray, 6), Ins(pp::Op::String16Set, 7),
      Ins(pp::Op::ArrayLength, 8, 2), Ins(pp::Op::ArrayLength, 9, 6), Ins(pp::Op::Halt)}};
  std::vector<uint8_t> bytes;
  String8(bytes, "abcd"); Word(bytes, -1);
  Word(bytes, 2); String8(bytes, "first"); Word(bytes, -1);
  Word(bytes, 1); String16(bytes, "second");
  Word(bytes, 2); Word(bytes, -1); Word(bytes, 18);
  Word(bytes, 1); Long(bytes, 19);
  Word(bytes, 3); bytes.insert(bytes.end(), {1, 2, 3, 0});
  Word(bytes, -1);
  execapp::test::ParcelFixture reader_fixture(bytes);
  auto reader = reader_fixture.reader();
  const auto result = pp::RunProgram(program, reader);
  Check(result.complete, "all string and array operations parse");
  Check(reader.position() == reader.size(), "containers exactly consume bytes");
  Check(result.registers[0].is_object && result.registers[0].number == 1 && result.registers[0].length == 4,
        "String8 exposes presence and length");
  Check(result.registers[1].number == 0 && result.registers[1].length == -1, "null string metadata");
  Check(result.registers[7].number == 1 && result.registers[7].length == 0, "null set encoding becomes empty set");
  Check(result.registers[8].number == 2 && result.registers[9].number == 3, "ArrayLength returns element counts");

  for (pp::Op op : {pp::Op::ReadString8Array, pp::Op::ReadString16Array, pp::Op::ReadIntArray,
                    pp::Op::ReadLongArray, pp::Op::ReadByteArray, pp::Op::EmptyList}) {
    for (int32_t count : {-1, 0}) {
      std::vector<uint8_t> data; Word(data, count);
      execapp::test::ParcelFixture input_fixture(data);
      auto input = input_fixture.reader();
      const auto parsed = pp::RunProgram(Single(op), input);
      Check(parsed.complete && parsed.registers[0].number == (count < 0 ? 0 : 1), "null/empty container handling");
    }
  }
}

void TestHelpersAndCapture() noexcept {
  auto bundle = Single(pp::Op::Bundle);
  bundle.instructions[0].flags = pp::kBundleHasIntent;
  for (int32_t length : {-1, 0, 4}) {
    std::vector<uint8_t> bytes; Word(bytes, length);
    if (length > 0) { Word(bytes, 0x4c444e42); Word(bytes, 0); Word(bytes, 1); }
    execapp::test::ParcelFixture reader_fixture(bytes);
    auto reader = reader_fixture.reader();
    const auto result = pp::RunProgram(bundle, reader);
    Check(result.complete && reader.position() == reader.size(), "Bundle framing and conditional trailer");
    Check(result.registers[0].number == (length < 0 ? 0 : 1), "Bundle nullness");
  }
  std::vector<uint8_t> no_trailer; Word(no_trailer, 4); Word(no_trailer, 0x4c444e44); Word(no_trailer, 0);
  execapp::test::ParcelFixture old_bundle_fixture(no_trailer);
  auto old_bundle = old_bundle_fixture.reader();
  Check(pp::RunProgram(Single(pp::Op::Bundle), old_bundle).complete, "explicit Bundle schema without trailer");

  for (int32_t value : {-1, 0, 1}) {
    std::vector<uint8_t> bytes; Word(bytes, value);
    execapp::test::ParcelFixture reader_fixture(bytes);
    auto reader = reader_fixture.reader();
    const auto result = pp::RunProgram(Single(pp::Op::NullableBoolean), reader);
    Check(result.complete && result.registers[0].number == (value == -1 ? 0 : 1), "nullable Boolean object nullness");
  }
  std::vector<uint8_t> text; Word(text, 1); String8(text, "label");
  execapp::test::ParcelFixture label_fixture(text);
  auto label = label_fixture.reader();
  const auto label_result = pp::RunProgram(Single(pp::Op::PlainCharSequence), label);
  Check(label_result.complete && label_result.registers[0].length == 5, "plain CharSequence grammar");

  std::vector<uint8_t> rectangle;
  for (int32_t value : {-5, 7, 1080, 2400}) Word(rectangle, value);
  auto rect = Single(pp::Op::ReadRect);
  rect.instructions[0].flags = pp::kCaptureRect;
  execapp::test::ParcelFixture capture_fixture(rectangle);
  auto capture = capture_fixture.reader();
  const auto captured = pp::RunProgram(rect, capture);
  Check(captured.complete && captured.has_bounds, "Rect captured in execution result");
  Check(captured.bounds.left == -5 && captured.bounds.top == 7 &&
        captured.bounds.right == 1080 && captured.bounds.bottom == 2400, "captured bounds values");
  execapp::test::ParcelFixture skipped_fixture(rectangle);
  auto skipped = skipped_fixture.reader();
  const auto uncaptured = pp::RunProgram(Single(pp::Op::ReadRect), skipped);
  Check(uncaptured.complete && !uncaptured.has_bounds, "uncaptured Rect stays opaque");
}

void TestFailureBoundsAndDiagnostics() noexcept {
  std::vector<uint8_t> invalid_length(272, 0);
  Word(invalid_length, 0x7fffffff);
  execapp::test::ParcelFixture reader_fixture(invalid_length, 272);
  auto reader = reader_fixture.reader();
  const auto result = pp::RunProgram(Single(pp::Op::ReadString8, "AnyFramework.arbitraryField"), reader);
  Check(!result.complete && result.consumed_bytes == 4 && reader.position() == 276, "bad length preserves failure cursor");
  Check(result.error.find("2147483647") != std::string::npos &&
        result.error.find("length_offset=272") != std::string::npos &&
        result.error.find("field=AnyFramework.arbitraryField") != std::string::npos &&
        result.error.find("Parcel byte 276") != std::string::npos, "failure has raw integer, field, and position");

  std::vector<uint8_t> invalid_element;
  Word(invalid_element, 2); Word(invalid_element, -1); Word(invalid_element, 0x7fffffff);
  execapp::test::ParcelFixture element_fixture(invalid_element);
  auto element_reader = element_fixture.reader();
  const auto element_result = pp::RunProgram(
      Single(pp::Op::ReadString8Array, "Array.values"), element_reader);
  Check(!element_result.complete && element_result.steps == 1 &&
        element_result.consumed_bytes == 12 && element_reader.position() == 12,
        "failed array element preserves consumed bytes and instruction count");
  Check(element_result.error.find("field=Array.values[1]") != std::string::npos &&
        element_result.error.find("field_start=8") != std::string::npos &&
        element_result.error.find("length_offset=8") != std::string::npos,
        "array failure retains the exact element and its wire offset");

  for (const auto& test : {
           std::pair<pp::Op, int32_t>{pp::Op::ReadBoolean, 2}, {pp::Op::NullableBoolean, -2},
           {pp::Op::PlainCharSequence, 0}, {pp::Op::EmptyList, 1},
           {pp::Op::ReadString16, -2}, {pp::Op::ReadIntArray, -2},
           {pp::Op::ReadIntArray, 4097}, {pp::Op::ReadByteArray, 1024 * 1024 + 1},
           {pp::Op::Bundle, 3}}) {
    std::vector<uint8_t> bytes; Word(bytes, test.second);
    execapp::test::ParcelFixture bad_fixture(bytes);
    auto bad = bad_fixture.reader();
    Check(!pp::RunProgram(Single(test.first), bad).complete, "unsupported marker or count fails closed");
  }
  for (pp::Op op : {pp::Op::ReadI32, pp::Op::ReadI64, pp::Op::ReadRect}) {
    execapp::test::ParcelFixture truncated_fixture({0, 0, 0});
    auto truncated = truncated_fixture.reader();
    Check(!pp::RunProgram(Single(op), truncated).complete && truncated.position() == 0,
          "fixed-width truncation rejected before read");
  }
  std::vector<uint8_t> short_text; Word(short_text, 5); Word(short_text, 0);
  execapp::test::ParcelFixture truncated_text_fixture(short_text);
  auto truncated_text = truncated_text_fixture.reader();
  Check(!pp::RunProgram(Single(pp::Op::ReadString16), truncated_text).complete, "string payload bounds checked");
  std::vector<uint8_t> bad_magic; Word(bad_magic, 4); Word(bad_magic, 0); Word(bad_magic, 0);
  execapp::test::ParcelFixture invalid_bundle_fixture(bad_magic);
  auto invalid_bundle = invalid_bundle_fixture.reader();
  Check(!pp::RunProgram(Single(pp::Op::Bundle), invalid_bundle).complete, "Bundle magic checked");

  pp::Program undefined{"Undefined", 1, {Ins(pp::Op::Move), Ins(pp::Op::Halt)}};
  execapp::test::ParcelFixture empty_fixture({});
  auto empty = empty_fixture.reader();
  Check(pp::RunProgram(undefined, empty).error.find("uninitialized") != std::string::npos,
        "uninitialized program register rejected");
  pp::Program forever{"Bounded", 2, {Ins(pp::Op::Const, 0), Ins(pp::Op::Const, 1, 0, 0, 1),
      Ins(pp::Op::Eq, 0, 0, 1, 0, 4), Ins(pp::Op::Jump, 0, 0, 0, 0, 2), Ins(pp::Op::Halt)}};
  pp::Limits limits; limits.max_steps = 11;
  const auto bounded = pp::RunProgram(forever, empty, limits);
  Check(!bounded.complete && bounded.steps == 11 && bounded.error.find("step limit") != std::string::npos,
        "input-dependent cycle obeys global instruction budget");
  limits.max_steps = 0;
  Check(!pp::RunProgram(forever, empty, limits).complete, "zero step budget invalid");
  limits.max_steps = std::numeric_limits<uint32_t>::max();
  Check(!pp::RunProgram(forever, empty, limits).complete, "execution limit has hard upper bound");
}

void TestEncodingAndValidation() {
  pp::Program program{"Discovered.Reader", 3, {
      Ins(pp::Op::Const, 0, 0, 0, std::numeric_limits<int64_t>::min()),
      Ins(pp::Op::ReadString8, 1, 0, 0, 0, 0, "AnyClass.unknownField"),
      Ins(pp::Op::Move, 2, 0), Ins(pp::Op::Halt)}};
  std::string error;
  std::vector<uint8_t> bytes;
  Check(pp::EncodeProgram(program, &bytes, &error), "encode data-only program");
  pp::Program decoded;
  Check(pp::DecodeProgram(bytes, &decoded, &error), "decode data-only program");
  Check(decoded.name == program.name && decoded.register_count == 3 && decoded.instructions.size() == 4 &&
        decoded.instructions[0].immediate == std::numeric_limits<int64_t>::min() &&
        decoded.instructions[1].field == "AnyClass.unknownField", "round trip preserves schema data");
  std::vector<uint8_t> reencoded;
  Check(pp::EncodeProgram(decoded, &reencoded, &error) && reencoded == bytes, "encoding is canonical");
  for (size_t count = 0; count < bytes.size(); ++count) {
    pp::Program unchanged = program;
    Check(!pp::DecodeProgram(bytes.data(), count, &unchanged, &error) && unchanged.name == program.name,
          "every truncated encoded prefix rejected without changing output");
  }
  const size_t first_instruction = 32 + program.name.size();
  for (const auto& mutation : {
           std::pair<size_t, uint32_t>{8, 2}, {16, pp::kMaxRegisters + 1},
           {20, pp::kMaxInstructions + 1}, {24, pp::kMaxNameBytes + 1}, {28, 1},
           {first_instruction, 999}, {first_instruction + 4, 9999},
           {first_instruction + 8, 1}, {first_instruction + 28, 1},
           {first_instruction + 32, 0xffffffffU}}) {
    auto broken = bytes;
    Patch32(broken, mutation.first, mutation.second);
    Check(!pp::DecodeProgram(broken, &decoded, &error), "malformed serialized opcode/header/operand rejected");
  }
  auto trailing = bytes; trailing.push_back(0); Patch32(trailing, 12, static_cast<uint32_t>(trailing.size()));
  Check(!pp::DecodeProgram(trailing, &decoded, &error), "trailing encoded data rejected");
  auto bad_magic = bytes; bad_magic[0] ^= 0x80;
  Check(!pp::DecodeProgram(bad_magic, &decoded, &error), "program magic checked");
  Check(!pp::DecodeProgram(nullptr, bytes.size(), &decoded, &error), "null encoded input rejected");
  Check(!pp::DecodeProgram(bytes, nullptr, &error), "null decode output rejected");
  Check(!pp::EncodeProgram(program, nullptr, &error), "null encode output rejected");

  auto invalid = program;
  invalid.instructions[0].field = "bad\nfield";
  Check(!pp::ValidateProgram(invalid, &error), "control character in field rejected");
  invalid.instructions[0].field = std::string("bad\xc0\x80", 5);
  Check(!pp::ValidateProgram(invalid, &error), "invalid UTF-8 field rejected");
  invalid.instructions[0].field = "Generic.\xce\xb1";
  Check(pp::ValidateProgram(invalid, &error), "valid Unicode field names allowed");
  invalid = program; invalid.instructions[1].flags = 1;
  Check(!pp::ValidateProgram(invalid, &error), "irrelevant flags rejected");
  invalid = program; invalid.instructions.back() = Ins(pp::Op::ReadI32);
  Check(!pp::ValidateProgram(invalid, &error), "fallthrough past end rejected");
  invalid = {"NoHalt", 0, {Ins(pp::Op::Jump), Ins(pp::Op::Halt)}};
  Check(!pp::ValidateProgram(invalid, &error), "unreachable Halt rejected");
  invalid = {"BadJump", 0, {Ins(pp::Op::Jump, 0, 0, 0, 0, 100), Ins(pp::Op::Halt)}};
  Check(!pp::ValidateProgram(invalid, &error), "out-of-range jump rejected");
}

}  // namespace

int main() {
  TestConditionalReadsAndLoop();
  TestScalarsArithmeticAndBranches();
  TestStringsAndContainers();
  TestHelpersAndCapture();
  TestFailureBoundsAndDiagnostics();
  TestEncodingAndValidation();
  std::cout << "parcel_program_test: " << checks << " checks, " << failures << " failures\n";
  return failures ? 1 : 0;
}
