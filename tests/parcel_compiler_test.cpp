#include "backend/android17/os/bootstrap/parcel/parcel_compiler.hpp"
#include "backend/android17/os/parcel/readers/parcel_memory_reader.hpp"

#include <cstdio>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace backend::android17::os::detail;
int checks = 0;
int failures = 0;

void Check(bool condition, const char* description) {
  ++checks;
  if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", description); }
}
std::string Key(const backend::common::os::detail::SnapshotMethod& method) { return method.owner + method.name + method.descriptor; }

// These are tiny assembled instruction fixtures, not DEX files. The production
// AOSP decoder validates their widths and operands; only indexed reference
// tables and object snapshots are supplied by this semantic test fixture.
struct Code {
  std::vector<uint8_t> bytes;
  size_t here() const { return bytes.size() / 2; }
  size_t emit(std::initializer_list<uint16_t> words) {
    const size_t offset = bytes.size();
    for (uint16_t word : words) { bytes.push_back(word & 255); bytes.push_back(word >> 8); }
    return offset / 2;
  }
  void invoke(uint8_t opcode, uint16_t method, std::initializer_list<uint16_t> arguments) {
    if (arguments.size() > 5) throw std::runtime_error("fixture has too many short invoke arguments");
    uint16_t registers = 0, fifth = 0;
    size_t i = 0;
    for (uint16_t reg : arguments) {
      if (i < 4) registers |= reg << (4 * i); else fifth = reg;
      ++i;
    }
    emit({static_cast<uint16_t>(opcode | (fifth << 8) | (arguments.size() << 12)), method, registers});
  }
  void constant(uint16_t reg, int value) {
    emit({static_cast<uint16_t>(0x12 | (reg << 8) | ((value & 15) << 12))});
  }
  void branch(size_t from, size_t to) {
    const auto distance = static_cast<uint16_t>(static_cast<int>(to) - static_cast<int>(from));
    bytes.at(from * 2 + 2) = distance & 255;
    bytes.at(from * 2 + 3) = distance >> 8;
  }
};

struct Fixture {
  std::map<std::string, backend::common::os::detail::ReaderMethod> methods;
  std::map<uint32_t, backend::common::os::detail::SnapshotMethod> method_refs;
  std::map<uint32_t, backend::common::os::detail::SnapshotField> field_refs;
  std::map<uint32_t, std::string> type_refs;
  ParcelCompileResolver resolver;
  backend::common::os::detail::SnapshotMethod root{"Lfixture/Record;", "<init>", "(Landroid/os/Parcel;)V"};

  Fixture() {
    method_refs[1] = {"Landroid/os/Parcel;", "readInt", "()I"};
    method_refs[2] = {"Landroid/os/Parcel;", "readString8", "()Ljava/lang/String;"};
    method_refs[3] = {"Landroid/os/Parcel;", "readBoolean", "()Z"};
    method_refs[4] = {"Landroid/os/Parcel;", "readLong", "()J"};
    field_refs[1] = {root.owner, "addedNumber", "I", false};
    field_refs[2] = {root.owner, "addedName", "Ljava/lang/String;", false};
    field_refs[3] = {root.owner, "enabled", "Z", false};
  }
  void add(const backend::common::os::detail::SnapshotMethod& key, uint32_t registers, uint32_t inputs, const Code& code,
           bool is_static = false) {
    backend::common::os::detail::ReaderMethod method;
    method.key = key; method.register_count = registers; method.input_words = inputs;
    method.is_static = is_static; method.bytecode = code.bytes;
    method.source = "synthetic-instructions";
    methods[Key(key)] = method;
  }
  ParcelBytecodeSource source() {
    ParcelBytecodeSource source;
    source.find_method = [&](const backend::common::os::detail::SnapshotMethod& key, backend::common::os::detail::ReaderMethod* output, std::string* error) {
      const auto found = methods.find(Key(key));
      if (found == methods.end()) { *error = "fixture method absent"; return false; }
      *output = found->second; return true;
    };
    source.method_reference = [&](uint32_t, uint32_t index, backend::common::os::detail::SnapshotMethod* output, std::string* error) {
      const auto found = method_refs.find(index);
      if (found == method_refs.end()) { *error = "fixture method reference absent"; return false; }
      *output = found->second; return true;
    };
    source.field_reference = [&](uint32_t, uint32_t index, backend::common::os::detail::SnapshotField* output, std::string* error) {
      const auto found = field_refs.find(index);
      if (found == field_refs.end()) { *error = "fixture field reference absent"; return false; }
      *output = found->second; return true;
    };
    source.type_reference = [&](uint32_t, uint32_t index, std::string* output, std::string* error) {
      const auto found = type_refs.find(index);
      if (found == type_refs.end()) { *error = "fixture type reference absent"; return false; }
      *output = found->second; return true;
    };
    return source;
  }
  bool compile(CompiledParcelReader* reader, std::string* error, SnapshotObjectId receiver = 17) {
    return CompileParcelReader(source(), resolver, root, receiver, reader, error);
  }
};

void Word(std::vector<uint8_t>& bytes, int32_t number) {
  const auto bits = static_cast<uint32_t>(number);
  for (unsigned i = 0; i < 4; ++i) bytes.push_back((bits >> (8 * i)) & 255);
}
void String(std::vector<uint8_t>& bytes, const std::string& text, bool wide = false) {
  Word(bytes, static_cast<int32_t>(text.size()));
  for (const char ch : text) { bytes.push_back(static_cast<uint8_t>(ch)); if (wide) bytes.push_back(0); }
  bytes.push_back(0);
  if (wide) bytes.push_back(0);
  while (bytes.size() % 4) bytes.push_back(0);
}
bool Executes(const parcel_program::Program& program, const std::vector<uint8_t>& bytes) {
  ParcelMemoryReader reader(bytes);
  const auto result = parcel_program::RunProgram(program, reader);
  if (!result.complete) std::fprintf(stderr, "fixture execution: %s\n", result.error.c_str());
  return result.complete && reader.position() == static_cast<int32_t>(bytes.size());
}
CompiledParcelReader Compile(Fixture& fixture) {
  CompiledParcelReader result;
  std::string error;
  const bool complete = fixture.compile(&result, &error);
  if (!complete) std::fprintf(stderr, "fixture compilation: %s\n", error.c_str());
  Check(complete, "compile synthetic Parcel-reader bytecode");
  return result;
}

void TestPrimitiveFields() {
  Fixture fixture;
  Code code;
  code.constant(0, -1);  // Regression: literal nibble is not part of register index.
  code.invoke(0x6e, 1, {2}); code.emit({0x000a}); code.emit({0x1059, 1});
  code.invoke(0x6e, 2, {2}); code.emit({0x000c}); code.emit({0x105b, 2});
  code.invoke(0x6e, 3, {2}); code.emit({0x000a}); code.emit({0x105c, 3});
  code.emit({0x000e});
  fixture.add(fixture.root, 3, 2, code);
  const auto reader = Compile(fixture);
  std::vector<uint8_t> bytes;
  Word(bytes, 37); String(bytes, "new field"); Word(bytes, 1);
  Check(Executes(reader.program, bytes), "discovered primitive field sequence consumes exact bytes");
  bool named = false;
  for (const auto& instruction : reader.program.instructions)
    named |= instruction.op == parcel_program::Op::ReadString8 && instruction.field == "Record.addedName";
  Check(named, "iput dataflow labels incoming read with discovered field name");
  std::vector<uint8_t> invalid;
  Word(invalid, 1); Word(invalid, INT32_MAX);
  ParcelMemoryReader memory(invalid);
  const auto result = parcel_program::RunProgram(reader.program, memory);
  Check(!result.complete && result.error.find("Record.addedName") != std::string::npos,
        "compiled reader preserves field-specific failure diagnostic");
  Check(reader.source_methods.size() == 1, "source trace includes the analyzed method");
}

void TestShadowAndBranch() {
  Fixture fixture;
  int snapshots = 0;
  fixture.resolver.read_field = [&](const backend::common::os::detail::SnapshotField&, SnapshotObjectId, SnapshotValue*, std::string*) {
    ++snapshots; return false;
  };
  Code code;
  code.invoke(0x6e, 1, {2}); code.emit({0x000a}); code.emit({0x1059, 1});
  code.emit({0x1052, 1});
  const size_t branch = code.emit({0x0038, 0});
  code.invoke(0x6e, 2, {2}); code.emit({0x000c}); code.emit({0x105b, 2});
  const size_t finish = code.here(); code.emit({0x000e}); code.branch(branch, finish);
  fixture.add(fixture.root, 3, 2, code);
  const auto reader = Compile(fixture);
  std::vector<uint8_t> absent; Word(absent, 0);
  std::vector<uint8_t> present; Word(present, 1); String(present, "branch");
  Check(Executes(reader.program, absent), "incoming zero controls the absent read branch");
  Check(Executes(reader.program, present), "incoming nonzero controls the present read branch");
  Check(snapshots == 0, "iget of an incoming iput field never snapshots sample object data");
}

void TestReadLoop() {
  Fixture fixture;
  Code code;
  code.invoke(0x6e, 1, {4}); code.emit({0x010a});
  code.constant(0, 0);
  const size_t loop = code.here();
  const size_t done = code.emit({0x1035, 0});  // if-ge v0,v1.
  code.invoke(0x6e, 2, {4}); code.emit({0x020c});
  code.emit({0x00d8, 0x0100});  // add-int/lit8 v0,v0,1.
  const size_t back = code.emit({0x0029, 0}); code.branch(back, loop);
  const size_t tail = code.here(); code.branch(done, tail);
  code.invoke(0x6e, 3, {4}); code.emit({0x000a}); code.emit({0x305c, 3}); code.emit({0x000e});
  fixture.add(fixture.root, 5, 2, code);
  const auto reader = Compile(fixture);
  std::vector<uint8_t> empty; Word(empty, 0); Word(empty, 1);
  std::vector<uint8_t> pair; Word(pair, 2); String(pair, "one"); String(pair, "two"); Word(pair, 1);
  Check(Executes(reader.program, empty), "zero count skips the preserved loop");
  Check(Executes(reader.program, pair), "incoming count controls two exact string iterations");
  std::vector<uint8_t> many; Word(many, 200);
  for (int i = 0; i < 200; ++i) Word(many, -1);
  Word(many, 1);
  ParcelMemoryReader memory(many);
  parcel_program::Limits limits; limits.max_steps = 80;
  const auto bounded = parcel_program::RunProgram(reader.program, memory, limits);
  Check(!bounded.complete && bounded.error.find("step limit") != std::string::npos,
        "preserved input-driven loops obey native execution fuel");
}

void TestInheritedBody() {
  Fixture fixture;
  backend::common::os::detail::SnapshotMethod base{"Lfixture/Base;", "<init>", "(Landroid/os/Parcel;)V"};
  fixture.method_refs[5] = base;
  fixture.field_refs[4] = {base.owner, "inherited", "I", false};
  Code parent;
  parent.invoke(0x6e, 1, {2}); parent.emit({0x000a}); parent.emit({0x1059, 4}); parent.emit({0x000e});
  fixture.add(base, 3, 2, parent);
  Code child;
  child.invoke(0x70, 5, {1, 2});
  child.invoke(0x6e, 2, {2}); child.emit({0x000c}); child.emit({0x105b, 2}); child.emit({0x000e});
  fixture.add(fixture.root, 3, 2, child);
  const auto reader = Compile(fixture);
  std::vector<uint8_t> bytes; Word(bytes, 42); String(bytes, "child");
  Check(Executes(reader.program, bytes), "inlined superclass body keeps its read order");
  Check(reader.source_methods.size() == 2, "dependency trace includes superclass constructor");
}

void TestStaticGateAndUnreachableHandler() {
  Fixture fixture;
  fixture.field_refs[5] = {"Lfixture/Flags;", "extra", "Z", true};
  bool enabled = false;
  fixture.resolver.read_field = [&](const backend::common::os::detail::SnapshotField&, SnapshotObjectId id, SnapshotValue* value, std::string*) {
    Check(id == 0, "static flag resolves without an instance handle");
    value->bits = enabled; return true;
  };
  Code code;
  code.emit({0x0063, 5});
  const size_t skip = code.emit({0x0038, 0});
  code.emit({0x0027});  // Reachable only when the static gate is enabled.
  const size_t done = code.here(); code.branch(skip, done);
  code.invoke(0x6e, 1, {2}); code.emit({0x000a}); code.emit({0x1059, 1}); code.emit({0x000e});
  code.emit({0x000d}); code.emit({0x0027});  // Not reachable via normal CFG.
  fixture.add(fixture.root, 3, 2, code);
  const auto reader = Compile(fixture);
  std::vector<uint8_t> bytes; Word(bytes, 8);
  Check(Executes(reader.program, bytes), "resolved false gate and unreachable exception handler emit no work");
  enabled = true;
  CompiledParcelReader rejected;
  rejected.program.name = "unchanged";
  std::string error;
  Check(!fixture.compile(&rejected, &error) && error.find("opcode 0x27") != std::string::npos,
        "reachable throw fails with named method and DEX offset");
  Check(rejected.program.name == "unchanged", "failed analysis publishes no partial reader");
}

void TestConcreteDispatchAndIdentity() {
  Fixture fixture;
  const backend::common::os::detail::SnapshotMethod declared{"Lfixture/Helper;", "read", "(Landroid/os/Parcel;)V"};
  const backend::common::os::detail::SnapshotMethod actual{"Lfixture/Concrete;", "read", "(Landroid/os/Parcel;)V"};
  fixture.method_refs[5] = declared;
  fixture.field_refs[5] = {fixture.root.owner, "helper", declared.owner, false};
  Code helper;
  helper.invoke(0x6e, 1, {2}); helper.emit({0x000a}); helper.emit({0x000e});
  fixture.add(actual, 3, 2, helper);
  Code root;
  root.emit({0x1054, 5}); root.invoke(0x72, 5, {0, 2}); root.emit({0x000e});
  fixture.add(fixture.root, 3, 2, root);
  SnapshotObjectId helper_id = 3001;
  bool resolve = true;
  fixture.resolver.read_field = [&](const backend::common::os::detail::SnapshotField&, SnapshotObjectId, SnapshotValue* value, std::string*) {
    value->kind = SnapshotValue::Kind::Object; value->object = helper_id;
    value->runtime_descriptor = actual.owner; return true;
  };
  fixture.resolver.resolve_virtual = [&](SnapshotObjectId id, const backend::common::os::detail::SnapshotMethod&, backend::common::os::detail::SnapshotMethod* output, std::string*) {
    Check(id == helper_id, "dispatch resolves using the concrete captured receiver");
    *output = actual; return resolve;
  };
  const auto first = Compile(fixture);
  helper_id = 9009;
  CompiledParcelReader second;
  std::string error;
  Check(fixture.compile(&second, &error, 999), "compile equivalent schema for different opaque snapshot identities");
  std::vector<uint8_t> first_encoding, second_encoding;
  Check(parcel_program::EncodeProgram(first.program, &first_encoding, &error) &&
            parcel_program::EncodeProgram(second.program, &second_encoding, &error) &&
            first_encoding == second_encoding,
        "snapshot IDs do not enter generated code or field labels");
  Check(first.resolved_constants == second.resolved_constants,
        "snapshot IDs do not enter dependency-equivalence traces");
  std::vector<uint8_t> bytes; Word(bytes, 7);
  Check(Executes(first.program, bytes), "actual override body contributes its wire reads");
  resolve = false;
  Check(!fixture.compile(&second, &error) && error.find("concrete helper dispatch failed") != std::string::npos,
        "unknown concrete dispatch is never replaced with interface default");
}

void TestContainerShadow() {
  Fixture fixture;
  const std::string helper = "Lcom/android/internal/util/Parcelling$BuiltIn$ForStringSet;";
  fixture.field_refs[5] = {fixture.root.owner, "helper", helper, true};
  fixture.field_refs[6] = {fixture.root.owner, "names", "Ljava/util/Set;", false};
  fixture.method_refs[5] = {helper, "unparcel", "(Landroid/os/Parcel;)Ljava/util/Set;"};
  fixture.method_refs[6] = {"Ljava/util/Set;", "isEmpty", "()Z"};
  Code code;
  code.emit({0x0062, 5}); code.invoke(0x6e, 5, {0, 2}); code.emit({0x000c});
  code.emit({0x105b, 6}); code.emit({0x1054, 6});
  code.invoke(0x72, 6, {0}); code.emit({0x000a});
  const size_t empty = code.emit({0x0039, 0});
  code.invoke(0x6e, 1, {2}); code.emit({0x000a});
  const size_t done = code.here(); code.branch(empty, done); code.emit({0x000e});
  fixture.add(fixture.root, 3, 2, code);
  const auto reader = Compile(fixture);
  std::vector<uint8_t> absent; Word(absent, -1);
  std::vector<uint8_t> present; Word(present, 1); String(present, "one", true); Word(present, 37);
  Check(Executes(reader.program, absent), "null-encoded StringSet behaves as empty nonnull set");
  Check(Executes(reader.program, present), "Set.isEmpty tests incoming shadow-field container length");
}

void TestStableFactoryCapture() {
  Fixture fixture;
  const backend::common::os::detail::SnapshotMethod factory{"Lfixture/Factory;", "make", "(Lfixture/Token;)Ljava/lang/Object;"};
  const backend::common::os::detail::SnapshotMethod declared{"Lfixture/Helper;", "read", "(Landroid/os/Parcel;)V"};
  const backend::common::os::detail::SnapshotMethod actual{"Lfixture/Implementation;", "read", "(Landroid/os/Parcel;)V"};
  fixture.method_refs[5] = factory;
  fixture.method_refs[6] = declared;
  fixture.type_refs[1] = declared.owner;
  fixture.field_refs[5] = {"Lfixture/Token;", "INSTANCE", "Lfixture/Token;", true};
  fixture.field_refs[6] = {fixture.root.owner, "extension", declared.owner, false};
  Code helper;
  helper.invoke(0x6e, 4, {3}); helper.emit({0x000b}); helper.emit({0x000e});
  fixture.add(actual, 4, 2, helper);
  Code root;
  root.emit({0x0062, 5}); root.invoke(0x71, 5, {0}); root.emit({0x000c});
  root.emit({0x001f, 1}); root.emit({0x205b, 6}); root.emit({0x2054, 6});
  root.invoke(0x72, 6, {0, 3}); root.emit({0x000e});
  fixture.add(fixture.root, 4, 2, root);
  int field_reads = 0;
  fixture.resolver.read_field = [&](const backend::common::os::detail::SnapshotField& field, SnapshotObjectId receiver,
                                     SnapshotValue* value, std::string*) {
    ++field_reads;
    Check(field.is_static ? receiver == 0 : receiver == 17,
          "factory result is captured only from the actual known receiver field");
    value->kind = SnapshotValue::Kind::Object;
    value->object = field.is_static ? 501 : 602;
    value->runtime_descriptor = field.is_static ? "Lfixture/Token;" : actual.owner;
    return true;
  };
  bool missing = false;
  fixture.resolver.resolve_virtual = [&](SnapshotObjectId receiver, const backend::common::os::detail::SnapshotMethod&,
                                          backend::common::os::detail::SnapshotMethod* output, std::string*) {
    Check(receiver == 602, "factory-derived dispatch uses the captured concrete extension");
    *output = actual;
    if (missing) output->owner = "Lfixture/MissingImplementation;";
    return true;
  };
  const auto reader = Compile(fixture);
  std::vector<uint8_t> bytes; Word(bytes, 7); Word(bytes, 9);
  Check(Executes(reader.program, bytes), "generic captured factory extension contributes its Parcel reads");
  Check(field_reads == 2, "static token and stable assigned helper are cached once per compilation");
  missing = true;
  CompiledParcelReader rejected;
  std::string error;
  Check(!fixture.compile(&rejected, &error) && error.find("MissingImplementation") != std::string::npos,
        "active extension without concrete bytecode fails with its exact missing method");
}

void TestTypedObjectsAndBounds() {
  Fixture fixture;
  fixture.root.owner = "Landroid/app/WindowConfiguration;";
  fixture.field_refs[5] = {fixture.root.owner, "mBounds", "Landroid/graphics/Rect;", false};
  fixture.field_refs[6] = {"Landroid/graphics/Rect;", "CREATOR", "Landroid/os/Parcelable$Creator;", true};
  fixture.field_refs[7] = {fixture.root.owner, "mAppBounds", "Landroid/graphics/Rect;", false};
  fixture.method_refs[5] = {"Landroid/graphics/Rect;", "readFromParcel", "(Landroid/os/Parcel;)V"};
  fixture.method_refs[6] = {"Landroid/os/Parcel;", "readTypedObject", "(Landroid/os/Parcelable$Creator;)Ljava/lang/Object;"};
  Code code;
  code.emit({0x1054, 5}); code.invoke(0x6e, 5, {0, 2});
  code.emit({0x0062, 6}); code.invoke(0x6e, 6, {2, 0}); code.emit({0x000c});
  code.emit({0x105b, 7}); code.emit({0x000e});
  fixture.add(fixture.root, 3, 2, code);
  fixture.resolver.read_field = [&](const backend::common::os::detail::SnapshotField&, SnapshotObjectId, SnapshotValue* value, std::string*) {
    value->kind = SnapshotValue::Kind::Object; value->object = 51;
    value->runtime_descriptor = "Landroid/graphics/Rect;"; return true;
  };
  fixture.resolver.resolve_virtual = [&](SnapshotObjectId, const backend::common::os::detail::SnapshotMethod& method,
                                          backend::common::os::detail::SnapshotMethod* output, std::string*) {
    *output = method; return true;
  };
  const auto reader = Compile(fixture);
  for (bool present : {false, true}) {
    std::vector<uint8_t> bytes;
    for (int value : {1, 2, 101, 202}) Word(bytes, value);
    Word(bytes, present ? 1 : 0);
    if (present) for (int value : {3, 4, 100, 200}) Word(bytes, value);
    ParcelMemoryReader memory(bytes);
    const auto executed = parcel_program::RunProgram(reader.program, memory);
    Check(executed.complete && memory.position() == static_cast<int32_t>(bytes.size()),
          "typed Rect presence preserves optional wire body");
    Check(memory.has_bounds && memory.bounds.left == 1 && memory.bounds.top == 2 &&
              memory.bounds.right == 101 && memory.bounds.bottom == 202,
          "only WindowConfiguration.mBounds produces the typed capture");
  }
  size_t captures = 0;
  for (const auto& instruction : reader.program.instructions)
    captures += instruction.op == parcel_program::Op::ReadRect &&
                (instruction.flags & parcel_program::kCaptureRect);
  Check(captures == 1, "optional app bounds do not duplicate the required bounds capture");
  fixture.resolver.resolve_virtual = [&](SnapshotObjectId, const backend::common::os::detail::SnapshotMethod& method,
                                          backend::common::os::detail::SnapshotMethod* output, std::string*) {
    *output = method; output->owner = "Lfixture/OverridingRect;"; return true;
  };
  CompiledParcelReader rejected;
  std::string error;
  Check(!fixture.compile(&rejected, &error) && error.find("OverridingRect") != std::string::npos,
        "unknown Rect override cannot silently use the built-in Rect codec");
}

void TestPublicClassMetadata() {
  Fixture fixture;
  fixture.method_refs[5] = {"Ljava/lang/Object;", "getClass", "()Ljava/lang/Class;"};
  fixture.method_refs[6] = {"Ljava/lang/Class;", "isPrimitive", "()Z"};
  fixture.method_refs[7] = {"Ljava/lang/Class;", "getName", "()Ljava/lang/String;"};
  fixture.method_refs[8] = {"Ljava/lang/Class;", "getClassLoader", "()Ljava/lang/ClassLoader;"};
  Code code;
  code.invoke(0x6e, 5, {3}); code.emit({0x000c});
  code.invoke(0x6e, 6, {0}); code.emit({0x010a});
  code.invoke(0x6e, 6, {0}); code.emit({0x010a});
  const auto primitive = code.emit({0x0139, 0});
  code.invoke(0x6e, 7, {0}); code.emit({0x020c});
  code.invoke(0x6e, 8, {0}); code.emit({0x020c});
  code.invoke(0x6e, 1, {4}); code.emit({0x010a});
  const auto done = code.here(); code.emit({0x000e}); code.branch(primitive, done);
  fixture.add(fixture.root, 5, 2, code);
  unsigned private_reads = 0, dispatches = 0, queries = 0;
  SnapshotObjectId root_id = 17, class_id = 201, name_id = 202;
  fixture.resolver.read_field = [&](const backend::common::os::detail::SnapshotField&, SnapshotObjectId, SnapshotValue*, std::string*) {
    ++private_reads; return false;
  };
  fixture.resolver.resolve_virtual = [&](SnapshotObjectId, const backend::common::os::detail::SnapshotMethod&, backend::common::os::detail::SnapshotMethod*, std::string*) {
    ++dispatches; return false;
  };
  bool bad_boolean = false;
  fixture.resolver.read_class_metadata = [&](SnapshotObjectId receiver, const backend::common::os::detail::SnapshotMethod& method,
                                              SnapshotMetadata* value, std::string*) {
    ++queries;
    *value = {};
    value->dependency = "class=" + fixture.root.owner;
    if (method.name == "getClass") {
      Check(receiver == root_id, "Object.getClass uses the retained bootstrap receiver");
      value->value.kind = SnapshotValue::Kind::Object;
      value->value.object = class_id;
      value->value.runtime_descriptor = "Ljava/lang/Class;";
    } else {
      Check(receiver == class_id, "Class queries use the retained Class returned by Object.getClass");
      if (method.name == "isPrimitive") {
        value->value.bits = bad_boolean ? 2 : 0;
        value->dependency += " result=" + std::to_string(value->value.bits);
      } else {
        value->value.kind = SnapshotValue::Kind::Object;
        if (method.name == "getName") {
          value->value.object = name_id;
          value->value.runtime_descriptor = "Ljava/lang/String;";
          value->dependency += " name=fixture.Record";
        } else value->dependency += " loader=null";
      }
    }
    return true;
  };
  const auto first = Compile(fixture);
  std::vector<uint8_t> bytes; Word(bytes, 19);
  Check(Executes(first.program, bytes), "Class metadata controls the correct incoming read branch");
  Check(private_reads == 0 && dispatches == 0,
        "Class metadata never inspects ART fields or compiles Class implementation bytecode");
  Check(queries == 4, "repeated pure Class query is captured once per compilation");
  root_id = 99; class_id = 901; name_id = 902;
  CompiledParcelReader second;
  std::string error;
  Check(fixture.compile(&second, &error, root_id), "metadata recompiles with independent probe handles");
  std::vector<uint8_t> first_bytes, second_bytes;
  Check(parcel_program::EncodeProgram(first.program, &first_bytes, &error) &&
        parcel_program::EncodeProgram(second.program, &second_bytes, &error) && first_bytes == second_bytes &&
        first.resolved_constants == second.resolved_constants,
        "metadata schema and dependency traces never encode opaque object identities");
  bad_boolean = true;
  Check(!fixture.compile(&second, &error, root_id) && error.find("incompatible value") != std::string::npos,
        "metadata resolver cannot inject a non-Boolean branch value");
}

void TestClassLiteralAndIncomingRejection() {
  Fixture fixture;
  fixture.type_refs[1] = "I";
  fixture.method_refs[5] = {"Ljava/lang/Class;", "isPrimitive", "()Z"};
  fixture.method_refs[6] = {"Ljava/lang/Object;", "getClass", "()Ljava/lang/Class;"};
  Code code;
  code.emit({0x001c, 1}); code.invoke(0x6e, 5, {0}); code.emit({0x000a});
  const auto skip = code.emit({0x0038, 0});
  code.invoke(0x6e, 1, {2}); code.emit({0x000a});
  const auto done = code.here(); code.emit({0x000e}); code.branch(skip, done);
  fixture.add(fixture.root, 3, 2, code);
  unsigned literals = 0, queries = 0;
  fixture.resolver.resolve_class = [&](const backend::common::os::detail::SnapshotMethod& context, const std::string& descriptor,
                                       SnapshotMetadata* value, std::string*) {
    ++literals;
    Check(context.owner == fixture.root.owner && descriptor == "I",
          "const-class retains its exact descriptor and defining class-loader context");
    *value = {};
    value->value.kind = SnapshotValue::Kind::Object;
    value->value.object = 30;
    value->value.runtime_descriptor = "Ljava/lang/Class;";
    value->dependency = "class=I";
    return true;
  };
  fixture.resolver.read_class_metadata = [&](SnapshotObjectId receiver, const backend::common::os::detail::SnapshotMethod&,
                                              SnapshotMetadata* value, std::string*) {
    ++queries;
    Check(receiver == 30, "primitive Class query uses resolved literal handle");
    *value = {};
    value->value.bits = 1;
    value->dependency = "class=I result=1";
    return true;
  };
  const auto compiled = Compile(fixture);
  std::vector<uint8_t> bytes; Word(bytes, 71);
  Check(Executes(compiled.program, bytes) && literals == 1 && queries == 1,
        "primitive Class literal is evaluated through the public metadata resolver");

  Code incoming;
  incoming.invoke(0x6e, 2, {2}); incoming.emit({0x000c});
  incoming.invoke(0x6e, 6, {0}); incoming.emit({0x000c}); incoming.emit({0x000e});
  fixture.add(fixture.root, 3, 2, incoming);
  CompiledParcelReader rejected;
  std::string error;
  Check(!fixture.compile(&rejected, &error) && error.find("incoming or unresolved receiver") != std::string::npos,
        "Object.getClass cannot freeze an object read from an incoming Parcel");
  Check(queries == 1, "incoming objects are rejected before any metadata JNI callback");

  fixture.method_refs[7] = {"Landroid/os/Parcel;", "readSparseArray",
                           "(Ljava/lang/ClassLoader;Ljava/lang/Class;)Landroid/util/SparseArray;"};
  Code unused;
  unused.emit({0x001c, 1}); unused.constant(1, 0);
  unused.invoke(0x6e, 7, {3, 1, 0}); unused.emit({0x000c}); unused.emit({0x000e});
  fixture.add(fixture.root, 4, 2, unused);
  const auto lazy = Compile(fixture);
  std::vector<uint8_t> empty; Word(empty, -1);
  Check(Executes(lazy.program, empty) && literals == 1,
        "an unused Class type argument does not trigger unnecessary JNI resolution");
}

void TestPrimitiveSnapshotGuardAndCallerChain() {
  Fixture fixture;
  const backend::common::os::detail::SnapshotMethod first{fixture.root.owner, "levelOne", "(Landroid/os/Parcel;)V"};
  const backend::common::os::detail::SnapshotMethod second{fixture.root.owner, "levelTwo", "(Landroid/os/Parcel;)V"};
  fixture.method_refs[5] = first;
  fixture.method_refs[6] = second;
  Code root; root.invoke(0x70, 5, {1, 2}); root.emit({0x000e});
  Code nested; nested.invoke(0x70, 6, {1, 2}); nested.emit({0x000e});
  Code leaf; leaf.emit({0x1052, 1}); leaf.emit({0x000e});
  fixture.add(fixture.root, 3, 2, root);
  fixture.add(first, 3, 2, nested);
  fixture.add(second, 3, 2, leaf);
  unsigned snapshots = 0;
  fixture.resolver.read_field = [&](const backend::common::os::detail::SnapshotField&, SnapshotObjectId, SnapshotValue*, std::string*) {
    ++snapshots; return true;
  };
  CompiledParcelReader rejected;
  std::string error;
  Check(!fixture.compile(&rejected, &error) && error.find("cannot freeze a primitive instance field") != std::string::npos,
        "ordinary instance primitives remain unfrozen even with a real bootstrap snapshot");
  Check(snapshots == 0, "primitive-instance rejection happens before JNI access");
  Check(error.find("levelTwo") != std::string::npos && error.find("[inline callers:") != std::string::npos &&
        error.find("levelOne") != std::string::npos && error.find("<init>") != std::string::npos &&
        error.find("at DEX pc 0x0") != std::string::npos,
        "failure diagnostics retain the leaf and full inline caller chain with instruction locations");
}

void TestAospConstantAndInvokeOperands() {
  Fixture fixture;
  Code code;
  code.constant(0, -8);
  code.emit({0x0013, 0x8000});
  code.emit({0x0014, 0, 0x8000});
  code.emit({0x0015, 0x8000});
  code.emit({0x0016, 0x8000});
  code.emit({0x0017, 0, 0x8000});
  code.emit({0x0018, 0, 0, 0, 0x8000});
  code.emit({0x0019, 0x8000});
  code.emit({0x000e});
  fixture.add(fixture.root, 4, 2, code);
  const auto reader = Compile(fixture);
  std::vector<int64_t> negative;
  for (const auto& instruction : reader.program.instructions) {
    if (instruction.op == parcel_program::Op::Const && instruction.immediate < 0)
      negative.push_back(instruction.immediate);
  }
  Check(negative == std::vector<int64_t>{-8, -32768, INT32_MIN, INT32_MIN, -32768,
                                       INT32_MIN, INT64_MIN, INT64_MIN},
        "every constant format preserves its signed value through AOSP operands and Parcel lowering");

  Code range;
  range.emit({0x0174, 1, 2});  // invoke-virtual/range {v2}, Parcel.readInt.
  range.emit({0x000a}); range.emit({0x1059, 1}); range.emit({0x000e});
  fixture.add(fixture.root, 3, 2, range);
  fixture.methods.at(Key(fixture.root)).output_words = 1;
  const auto ranged_reader = Compile(fixture);
  std::vector<uint8_t> input; Word(input, 19);
  Check(Executes(ranged_reader.program, input),
        "range-invoke operands reach the same Parcel primitive and field lowering");
  fixture.methods.at(Key(fixture.root)).output_words = 0;
  CompiledParcelReader rejected;
  std::string error;
  Check(!fixture.compile(&rejected, &error) && error.find("outs_size") != std::string::npos,
        "AOSP code-item outgoing register metadata bounds every invocation");
}

void TestPayloadAndExceptionBoundaries() {
  Fixture fixture;
  Code code;
  code.emit({0x0029, 8});  // Jump over a packed-switch payload to return-void.
  code.emit({0x0100, 1, 0, 0, 2, 0});
  code.emit({0x000e});
  fixture.add(fixture.root, 3, 2, code);
  Check(Executes(Compile(fixture).program, {}),
        "bounded unreachable payloads do not become compiler control-flow nodes");
  code.branch(0, 2);  // A payload start is data, even though it is a decoded boundary.
  fixture.add(fixture.root, 3, 2, code);
  CompiledParcelReader rejected;
  std::string error;
  Check(!fixture.compile(&rejected, &error) && error.find("instruction boundary") != std::string::npos,
        "branches cannot enter a DEX data payload");

  Code exception;
  exception.emit({0x0013, 1}); exception.emit({0x000e});
  exception.emit({0x000d}); exception.emit({0x000e});
  fixture.add(fixture.root, 3, 2, exception);
  auto& method = fixture.methods.at(Key(fixture.root));
  method.try_regions = {{0, 2, {{3, "Ljava/lang/Exception;"}}}};
  Check(Executes(Compile(fixture).program, {}),
        "valid AOSP try/handler metadata preserves successful-path reader compilation");
  method.try_regions.front().start_dex_pc = 1;
  Check(!fixture.compile(&rejected, &error) && error.find("exception region boundary") != std::string::npos,
        "try ranges cannot begin inside a decoded instruction operand");
  method.try_regions.front().start_dex_pc = 0;
  method.try_regions.front().code_unit_count = 1;
  Check(!fixture.compile(&rejected, &error) && error.find("exception region boundary") != std::string::npos,
        "try ranges cannot end inside a decoded instruction operand");
  method.try_regions.front().code_unit_count = 2;
  method.try_regions.front().handlers.front().target_dex_pc = 1;
  Check(!fixture.compile(&rejected, &error) && error.find("exception handler boundary") != std::string::npos,
        "exception handlers must target an executable instruction boundary");
  method.try_regions.front().handlers.front().target_dex_pc = 3;
  method.bytecode[6] = 0x0a;
  Check(!fixture.compile(&rejected, &error) && error.find("exception handler boundary") != std::string::npos,
        "exception handlers cannot begin with move-result");
}

void TestMalformedInputs() {
  Fixture fixture;
  Code bad;
  bad.emit({0x0029, 1}); bad.emit({0x000e});
  fixture.add(fixture.root, 3, 2, bad);
  CompiledParcelReader output;
  std::string error;
  Check(!fixture.compile(&output, &error) && error.find("instruction boundary") != std::string::npos,
        "branch into an instruction operand is rejected");
  Code uninitialized;
  uninitialized.emit({0x0038, 2}); uninitialized.emit({0x000e});
  fixture.add(fixture.root, 3, 2, uninitialized);
  Check(!fixture.compile(&output, &error) && error.find("uninitialized") != std::string::npos,
        "branch on an uninitialized register is rejected");
  Code fallthrough; fallthrough.constant(0, 0);
  fixture.add(fixture.root, 3, 2, fallthrough);
  Check(!fixture.compile(&output, &error), "reader may not fall off the end of its method");
  Code stale_result;
  stale_result.invoke(0x6e, 1, {2}); stale_result.constant(0, 0);
  stale_result.emit({0x000a}); stale_result.emit({0x000e});
  fixture.add(fixture.root, 3, 2, stale_result);
  Check(!fixture.compile(&output, &error) && error.find("immediately follow") != std::string::npos,
        "move-result may not reuse a stale invocation result");
  Code simple; simple.emit({0x000e});
  fixture.add(fixture.root, parcel_program::kMaxRegisters + 1, 2, simple);
  Check(!fixture.compile(&output, &error) && error.find("register limit") != std::string::npos,
        "oversized Java register frame is rejected before dataflow allocation");
  Code truncated; truncated.emit({0x0013});
  fixture.add(fixture.root, 3, 2, truncated);
  Check(!fixture.compile(&output, &error) && error.find("AOSP rejected") != std::string::npos &&
            error.find("truncated") != std::string::npos,
        "actual AOSP boundary validation rejects a truncated instruction before lowering");
  Code recursive;
  fixture.method_refs[5] = fixture.root;
  recursive.invoke(0x70, 5, {1, 2}); recursive.emit({0x000e});
  fixture.add(fixture.root, 3, 2, recursive);
  Check(!fixture.compile(&output, &error) && error.find("recursive") != std::string::npos,
        "recursive helpers fail within the bounded extraction contract");
  auto missing = fixture.source(); missing.type_reference = {};
  Check(!CompileParcelReader(missing, {}, fixture.root, 0, &output, &error),
        "missing DEX metadata callback is rejected");
  Check(!CompileParcelReader(fixture.source(), {}, fixture.root, 0, nullptr, &error),
        "null compiler output is rejected");
}
}  // namespace

int main() {
  TestPrimitiveFields();
  TestShadowAndBranch();
  TestReadLoop();
  TestInheritedBody();
  TestStaticGateAndUnreachableHandler();
  TestConcreteDispatchAndIdentity();
  TestContainerShadow();
  TestStableFactoryCapture();
  TestTypedObjectsAndBounds();
  TestAospConstantAndInvokeOperands();
  TestPayloadAndExceptionBoundaries();
  TestPublicClassMetadata();
  TestClassLiteralAndIncomingRejection();
  TestPrimitiveSnapshotGuardAndCallerChain();
  TestMalformedInputs();
  std::printf("parcel_compiler_test: %d checks, %d failures (synthetic instruction fixtures)\n", checks, failures);
  return failures ? 1 : 0;
}
