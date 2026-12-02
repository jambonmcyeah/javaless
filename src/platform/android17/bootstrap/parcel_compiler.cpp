#include "bootstrap/parcel_compiler.h"

#include <algorithm>
#include <deque>
#include <iomanip>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace execapp {
namespace {

// Operand formats follow https://source.android.com/docs/core/runtime/dalvik-bytecode.
// This file never reads a DEX header or reference table: LIEF supplies the
// method bytes, instruction boundaries, descriptors, and indexed references.

using parcel_program::Instruction;
using parcel_program::Op;
constexpr uint32_t kNone = UINT32_MAX;
constexpr size_t kMaxMethods = 128;
constexpr size_t kMaxDepth = 16;
constexpr size_t kMaxMethodBytes = 128 * 1024;
constexpr size_t kMaxTotalMethodBytes = 1024 * 1024;
constexpr size_t kMaxStateFacts = 256 * 1024;
constexpr size_t kMaxAnalysisSteps = 65536;
constexpr const char* kParcel = "Landroid/os/Parcel;";

std::string MethodName(const SnapshotMethod& method) {
  return method.owner + "->" + method.name + method.descriptor;
}
std::string FieldName(const SnapshotField& field) {
  std::string owner = field.owner;
  if (!owner.empty() && owner.back() == ';') owner.pop_back();
  const size_t slash = owner.rfind('/');
  if (slash != std::string::npos) owner.erase(0, slash + 1);
  else if (!owner.empty() && owner.front() == 'L') owner.erase(0, 1);
  return owner + "." + field.name;
}
std::string FieldKey(const SnapshotField& field) {
  return field.owner + "->" + field.name + ":" + field.descriptor;
}
bool ObjectType(const std::string& type) {
  return !type.empty() && (type.front() == 'L' || type.front() == '[');
}
int64_t SignedBits(uint64_t bits) {
  return bits <= uint64_t{INT64_MAX} ? static_cast<int64_t>(bits)
                                   : -1 - static_cast<int64_t>(~bits);
}
int64_t Signed32(uint32_t bits) {
  return bits <= uint32_t{INT32_MAX} ? static_cast<int64_t>(bits)
                                   : static_cast<int64_t>(bits) - 0x100000000LL;
}

struct Signature {
  std::vector<std::string> parameters;
  std::string result;
  uint32_t words = 0;
};
Signature ParseSignature(const std::string& descriptor) {
  Signature signature;
  size_t position = 0;
  const auto type = [&]() {
    const size_t start = position;
    while (position < descriptor.size() && descriptor[position] == '[') ++position;
    if (position >= descriptor.size()) throw std::runtime_error("invalid method descriptor");
    if (descriptor[position] == 'L') {
      const size_t end = descriptor.find(';', position);
      if (end == std::string::npos) throw std::runtime_error("unterminated method descriptor");
      position = end + 1;
    } else {
      if (std::string("VZBSCIJFD").find(descriptor[position]) == std::string::npos)
        throw std::runtime_error("unsupported method descriptor");
      ++position;
    }
    return descriptor.substr(start, position - start);
  };
  if (descriptor.empty() || descriptor[position++] != '(')
    throw std::runtime_error("invalid method descriptor");
  while (position < descriptor.size() && descriptor[position] != ')') {
    const auto parameter = type();
    if (parameter == "V") throw std::runtime_error("void method parameter");
    signature.parameters.push_back(parameter);
    signature.words += parameter == "J" || parameter == "D" ? 2 : 1;
  }
  if (position >= descriptor.size() || descriptor[position++] != ')')
    throw std::runtime_error("invalid method descriptor");
  signature.result = type();
  if (position != descriptor.size()) throw std::runtime_error("trailing method descriptor data");
  return signature;
}

enum class Kind { Uninitialized, Constant, Number, Parcel, Object, WireObject, Opaque, HighWord };
struct Fact {
  Kind kind = Kind::Uninitialized;
  int64_t number = 0;
  uint32_t identity = 0;
  SnapshotObjectId snapshot = 0;
  std::string type;
  std::string literal_class;
  std::string literal_owner;
  std::string creator;
  std::string field;
  uint32_t origin = kNone;
  bool operator==(const Fact& other) const {
    return kind == other.kind && number == other.number && identity == other.identity &&
           snapshot == other.snapshot && type == other.type &&
           literal_class == other.literal_class && literal_owner == other.literal_owner && creator == other.creator &&
           field == other.field && origin == other.origin;
  }
};
Fact Constant(int64_t value) { Fact fact; fact.kind = Kind::Constant; fact.number = value; return fact; }
Fact Numeric() { Fact fact; fact.kind = Kind::Number; return fact; }
Fact MergeFact(const Fact& left, const Fact& right) {
  if (left == right) return left;
  if (left.kind == Kind::Uninitialized || right.kind == Kind::Uninitialized) return {};
  Fact merged;
  if ((left.kind == Kind::Number || left.kind == Kind::Constant) &&
      (right.kind == Kind::Number || right.kind == Kind::Constant)) {
    merged.kind = Kind::Number;
  } else if ((left.kind == Kind::WireObject &&
              (right.kind == Kind::WireObject || (right.kind == Kind::Constant && right.number == 0))) ||
             (right.kind == Kind::WireObject && left.kind == Kind::Constant && left.number == 0)) {
    merged.kind = Kind::WireObject;
    merged.type = left.kind == Kind::WireObject ? left.type : right.type;
  } else {
    merged.kind = Kind::Opaque;
  }
  if (left.origin == right.origin) merged.origin = left.origin;
  if (left.field == right.field) merged.field = left.field;
  return merged;
}
using State = std::map<uint32_t, Fact>;
Fact GetFact(const State& state, uint32_t slot) {
  const auto found = state.find(slot);
  return found == state.end() ? Fact{} : found->second;
}

struct Frame;
struct Action {
  Instruction instruction;
  uint32_t target_node = kNone;
  uint32_t target_local = kNone;
};
struct Node {
  Frame* frame = nullptr;
  size_t pc = 0;
  uint32_t id = 0;
  bool reached = false;
  bool queued = false;
  State input;
  std::vector<Action> actions;
  std::vector<uint32_t> scratch;
  std::string inferred_field;
  Frame* callee = nullptr;
  uint32_t object_identity = 0;
};
struct Frame {
  ReaderMethod method;
  Signature signature;
  Frame* parent = nullptr;
  Node* caller = nullptr;
  uint32_t base = 0;
  uint32_t result = 0;
  size_t depth = 0;
  std::map<size_t, size_t> sizes;
  std::map<size_t, uint32_t> nodes;
};

class Compiler {
 public:
  Compiler(const ParcelBytecodeSource& source, const ParcelCompileResolver& resolver)
      : source_(source), resolver_(resolver) {}

  CompiledParcelReader Compile(const SnapshotMethod& method, SnapshotObjectId receiver) {
    if (!source_.find_method || !source_.method_reference || !source_.field_reference ||
        !source_.type_reference || !source_.instruction_size)
      throw std::runtime_error("missing LIEF bytecode-source callback");
    zero_ = Allocate();
    Frame* root = NewFrame(method, nullptr, nullptr);
    State initial;
    initial[zero_] = Constant(0);
    uint32_t input = root->base + root->method.register_count - root->method.input_words;
    if (!root->method.is_static) {
      Fact self;
      self.kind = Kind::Object;
      self.identity = ++identities_;
      self.snapshot = receiver;
      self.type = method.owner;
      if (receiver) snapshot_identities_.emplace(receiver, self.identity);
      initial[input++] = self;
    }
    for (const auto& parameter : root->signature.parameters) {
      if (parameter != kParcel) throw std::runtime_error("root reader must accept only a Parcel");
      Fact parcel;
      parcel.kind = Kind::Parcel;
      parcel.type = kParcel;
      initial[input++] = parcel;
    }
    if (root->signature.parameters.size() != 1)
      throw std::runtime_error("root reader must have one Parcel parameter");
    const uint32_t entry = NodeAt(root, 0);
    Offer(entry, initial);
    size_t iterations = 0;
    while (!work_.empty()) {
      if (++iterations > kMaxAnalysisSteps) throw std::runtime_error("reader analysis work limit exceeded");
      const uint32_t id = work_.front();
      work_.pop_front();
      Node& node = *nodes_.at(id);
      node.queued = false;
      try {
        Transfer(node);
      } catch (const std::exception& exception) {
        std::ostringstream location;
        location << MethodName(node.frame->method.key) << " at DEX pc 0x" << std::hex
                 << node.pc / 2 << ": " << exception.what();
        // A work-list failure is not a C++ call-stack unwind. Preserve the
        // explicit inlining chain so an unsupported core helper can be traced
        // back to the framework reader that requested it.
        if (node.frame->caller) {
          location << " [inline callers:";
          for (const Frame* current = node.frame; current->caller; current = current->parent) {
            if (location.tellp() > 3500) { location << " ..."; break; }
            location << " " << MethodName(current->parent->method.key) << " at DEX pc 0x"
                     << current->caller->pc / 2;
            if (current->parent->caller) location << " <-";
          }
          location << "]";
        }
        throw std::runtime_error(location.str());
      }
    }
    CompiledParcelReader result;
    result.program.name = method.owner;
    result.program.register_count = registers_;
    // Initial Java object references are data-only presence values in the
    // extracted reader. Their opaque bootstrap handles never leave analysis.
    for (const auto& [slot, fact] : initial) {
      Instruction init;
      init.op = Op::Const;
      init.dst = slot;
      init.immediate = fact.kind == Kind::Constant ? fact.number : 1;
      result.program.instructions.push_back(std::move(init));
    }
    Instruction jump;
    jump.op = Op::Jump;
    const size_t root_jump = result.program.instructions.size();
    result.program.instructions.push_back(jump);
    std::vector<uint32_t> starts(nodes_.size(), kNone);
    std::set<uint32_t> reachable;
    std::deque<uint32_t> pending{entry};
    while (!pending.empty()) {
      const uint32_t id = pending.front(); pending.pop_front();
      if (!reachable.insert(id).second) continue;
      for (const auto& action : nodes_.at(id)->actions)
        if (action.target_node != kNone) pending.push_back(action.target_node);
    }
    for (uint32_t id : reachable) {
      starts[id] = static_cast<uint32_t>(result.program.instructions.size());
      const auto& node = *nodes_[id];
      if (node.actions.empty()) throw std::runtime_error("reachable reader block has no terminator");
      for (const auto& action : node.actions) {
        auto instruction = action.instruction;
        if (!node.inferred_field.empty() && instruction.op >= Op::ReadI32 && instruction.op <= Op::ReadRect)
          instruction.field = node.inferred_field;
        result.program.instructions.push_back(std::move(instruction));
      }
    }
    result.program.instructions[root_jump].target = starts.at(entry);
    for (uint32_t id : reachable) {
      const auto& actions = nodes_[id]->actions;
      for (size_t i = 0; i < actions.size(); ++i) {
        auto& instruction = result.program.instructions[starts[id] + i];
        if (actions[i].target_node != kNone) instruction.target = starts.at(actions[i].target_node);
        else if (actions[i].target_local != kNone) instruction.target = starts[id] + actions[i].target_local;
      }
    }
    std::string error;
    if (!parcel_program::ValidateProgram(result.program, &error))
      throw std::runtime_error("extracted reader validation: " + error);
    result.source_methods.assign(sources_.begin(), sources_.end());
    result.resolved_constants.assign(constants_.begin(), constants_.end());
    return result;
  }

 private:
  uint32_t Allocate(uint32_t count = 1) {
    if (!count || count > parcel_program::kMaxRegisters - registers_)
      throw std::runtime_error("extracted reader register limit exceeded");
    const uint32_t result = registers_; registers_ += count; return result;
  }
  Frame* NewFrame(const SnapshotMethod& key, Frame* parent, Node* caller) {
    if (frames_.size() >= kMaxMethods || (parent && parent->depth + 1 >= kMaxDepth))
      throw std::runtime_error("reader helper depth/count limit exceeded");
    for (Frame* ancestor = parent; ancestor; ancestor = ancestor->parent)
      if (MethodName(ancestor->method.key) == MethodName(key))
        throw std::runtime_error("recursive reader helper " + MethodName(key));
    auto frame = std::make_unique<Frame>();
    std::string error;
    if (!source_.find_method(key, &frame->method, &error))
      throw std::runtime_error("unsupported reader helper " + MethodName(key) + ": " + error);
    frame->signature = ParseSignature(frame->method.key.descriptor);
    const auto& method = frame->method;
    if (method.bytecode.empty() || method.bytecode.size() > kMaxMethodBytes ||
        (method.bytecode.size() & 1) || method.register_count == 0 ||
        method.input_words > method.register_count ||
        method.input_words != frame->signature.words + (method.is_static ? 0 : 1))
      throw std::runtime_error("invalid or unavailable reader method body " + MethodName(key));
    if (method.bytecode.size() > kMaxTotalMethodBytes - method_bytes_)
      throw std::runtime_error("reader helper bytecode budget exceeded");
    method_bytes_ += method.bytecode.size();
    for (size_t pc = 0; pc < method.bytecode.size();) {
      const size_t size = source_.instruction_size(method.bytecode, pc);
      if (!size || (size & 1) || size > method.bytecode.size() - pc)
        throw std::runtime_error("LIEF rejected instruction boundary in " + MethodName(key));
      frame->sizes.emplace(pc, size);
      pc += size;
    }
    frame->base = Allocate(method.register_count);
    frame->result = Allocate();
    frame->parent = parent;
    frame->caller = caller;
    frame->depth = parent ? parent->depth + 1 : 0;
    sources_.insert(MethodName(key) + " [source=" + method.source + "]");
    Frame* result = frame.get();
    frames_.push_back(std::move(frame));
    return result;
  }
  uint32_t NodeAt(Frame* frame, size_t pc) {
    if (!frame->sizes.count(pc)) throw std::runtime_error("branch is not an instruction boundary");
    const auto previous = frame->nodes.find(pc);
    if (previous != frame->nodes.end()) return previous->second;
    if (nodes_.size() >= parcel_program::kMaxInstructions)
      throw std::runtime_error("reader control-flow node limit exceeded");
    auto node = std::make_unique<Node>();
    node->frame = frame; node->pc = pc; node->id = static_cast<uint32_t>(nodes_.size());
    frame->nodes.emplace(pc, node->id);
    const uint32_t result = node->id;
    nodes_.push_back(std::move(node));
    return result;
  }
  void Offer(uint32_t id, const State& incoming) {
    auto& node = *nodes_.at(id);
    bool changed = !node.reached;
    if (!node.reached) {
      if (incoming.size() > kMaxStateFacts - state_facts_)
        throw std::runtime_error("reader analysis state budget exceeded");
      state_facts_ += incoming.size();
      node.input = incoming;
      node.reached = true;
    } else {
      State merged;
      for (const auto& [slot, fact] : node.input) merged[slot] = MergeFact(fact, GetFact(incoming, slot));
      for (const auto& [slot, fact] : incoming) {
        (void)fact;
        if (!node.input.count(slot)) merged[slot] = {};
      }
      changed = merged != node.input;
      if (changed) {
        const size_t other_facts = state_facts_ - node.input.size();
        if (merged.size() > kMaxStateFacts - other_facts)
          throw std::runtime_error("reader analysis state budget exceeded");
        state_facts_ = other_facts + merged.size();
        node.input = std::move(merged);
      }
    }
    if (changed && !node.queued) { work_.push_back(id); node.queued = true; }
  }
  uint16_t Word(const Node& node, size_t offset = 0) const {
    const auto& bytes = node.frame->method.bytecode;
    if (offset + 2 > node.frame->sizes.at(node.pc)) throw std::runtime_error("truncated instruction operand");
    return uint16_t{bytes[node.pc + offset]} | (uint16_t{bytes[node.pc + offset + 1]} << 8);
  }
  uint32_t Word32(const Node& node, size_t offset) const {
    return uint32_t{Word(node, offset)} | (uint32_t{Word(node, offset + 2)} << 16);
  }
  uint32_t Register(const Node& node, uint32_t local) const {
    if (local >= node.frame->method.register_count) throw std::runtime_error("invalid DEX register index");
    return node.frame->base + local;
  }
  uint32_t Scratch(Node& node, size_t index) {
    while (node.scratch.size() <= index) node.scratch.push_back(Allocate());
    return node.scratch[index];
  }
  std::string Location(const Node& node) const {
    std::ostringstream out;
    out << node.frame->method.key.owner << "." << node.frame->method.key.name << "@" << std::hex << node.pc / 2;
    return out.str();
  }
  void Add(Node& node, Op op, uint32_t dst = 0, uint32_t src = 0,
           uint32_t rhs = 0, int64_t immediate = 0) {
    if (action_count_ >= parcel_program::kMaxInstructions)
      throw std::runtime_error("extracted reader instruction limit exceeded");
    Instruction instruction;
    instruction.op = op; instruction.dst = dst; instruction.src = src;
    instruction.rhs = rhs; instruction.immediate = immediate;
    instruction.field = Location(node);
    node.actions.push_back({std::move(instruction), kNone, kNone});
    ++action_count_;
  }
  void Edge(Node& node, uint32_t target, const State& state) {
    Add(node, Op::Jump);
    node.actions.back().target_node = target;
    Offer(target, state);
  }
  void Next(Node& node, const State& state) {
    Edge(node, NodeAt(node.frame, node.pc + node.frame->sizes.at(node.pc)), state);
  }
  size_t BranchPc(const Node& node, int64_t words) const {
    const int64_t target = static_cast<int64_t>(node.pc) + words * 2;
    if (target < 0 || static_cast<uint64_t>(target) >= node.frame->method.bytecode.size())
      throw std::runtime_error("branch target is outside reader method");
    return static_cast<size_t>(target);
  }
  SnapshotField Field(const Node& node, uint32_t index, bool is_static) const {
    SnapshotField field;
    std::string error;
    if (!source_.field_reference(node.frame->method.unit, index, &field, &error))
      throw std::runtime_error("unresolved field reference: " + error);
    field.is_static = is_static;
    return field;
  }
  std::string Type(const Node& node, uint32_t index) const {
    std::string type, error;
    if (!source_.type_reference(node.frame->method.unit, index, &type, &error))
      throw std::runtime_error("unresolved type reference: " + error);
    return type;
  }
  uint32_t FieldSlot(const Fact& receiver, const SnapshotField& field) {
    if (receiver.kind != Kind::Object || !receiver.identity)
      throw std::runtime_error("field access has no proven receiver identity: " + FieldKey(field));
    const auto key = std::make_pair(receiver.identity, FieldKey(field));
    auto found = fields_.find(key);
    if (found == fields_.end()) found = fields_.emplace(key, Allocate()).first;
    return found->second;
  }
  Fact Snapshot(const SnapshotField& field, const Fact& receiver) {
    if (!field.is_static && !receiver.snapshot)
      throw std::runtime_error("cannot snapshot an incoming or unresolved instance field: " + FieldKey(field));
    if (!field.is_static && !ObjectType(field.descriptor))
      throw std::runtime_error("cannot freeze a primitive instance field from a bootstrap sample: " + FieldKey(field));
    const auto key = std::make_pair(field.is_static ? 0 : receiver.snapshot, FieldKey(field));
    const auto cached = snapshots_.find(key);
    if (cached != snapshots_.end()) return cached->second;
    SnapshotValue value;
    std::string error;
    if (!resolver_.read_field || !resolver_.read_field(field, key.first, &value, &error))
      throw std::runtime_error("bootstrap field resolution failed for " + FieldKey(field) + ": " + error);
    if (ObjectType(field.descriptor) != (value.kind == SnapshotValue::Kind::Object))
      throw std::runtime_error("bootstrap field resolution returned an incompatible value: " + FieldKey(field));
    Fact fact;
    std::string description;
    if (value.kind == SnapshotValue::Kind::Object) {
      if (!value.object) { fact = Constant(0); description = "null"; }
      else {
        fact.kind = Kind::Object;
        const auto identity = snapshot_identities_.find(value.object);
        if (identity != snapshot_identities_.end()) fact.identity = identity->second;
        else {
          fact.identity = ++identities_;
          snapshot_identities_.emplace(value.object, fact.identity);
        }
        fact.snapshot = value.object;
        fact.type = value.runtime_descriptor.empty() ? field.descriptor : value.runtime_descriptor;
        description = "object(" + fact.type + ")";
      }
    } else {
      fact = Constant(SignedBits(value.bits));
      description = "bits(" + std::to_string(value.bits) + ")";
    }
    fact.field = FieldName(field);
    // A snapshot ID is only a temporary JNI handle. It must not make probe
    // equivalence depend on the identity of actual/default/copy objects.
    constants_.insert("field " + FieldKey(field) + "=" + description);
    snapshots_.emplace(key, fact);
    return fact;
  }
  Fact MetadataFact(const SnapshotMetadata& metadata, const std::string& type,
                    const std::string& operation) {
    if (metadata.dependency.empty() || metadata.dependency.size() > 3072 ||
        metadata.dependency.find('\0') != std::string::npos)
      throw std::runtime_error("invalid bounded Class metadata dependency: " + operation);
    const auto& value = metadata.value;
    if (ObjectType(type) != (value.kind == SnapshotValue::Kind::Object) ||
        (type == "Z" && (value.kind != SnapshotValue::Kind::Int32 || value.bits > 1)))
      throw std::runtime_error("Class metadata returned an incompatible value: " + operation);
    Fact fact;
    if (value.kind != SnapshotValue::Kind::Object) {
      fact = Constant(SignedBits(value.bits));
    } else if (!value.object) {
      fact = Constant(0);
    } else {
      if (value.runtime_descriptor.empty() || !ObjectType(value.runtime_descriptor))
        throw std::runtime_error("Class metadata object has no proven runtime type: " + operation);
      const auto [identity, inserted] = snapshot_identities_.try_emplace(value.object, 0);
      if (inserted) identity->second = ++identities_;
      fact.kind = Kind::Object;
      fact.identity = identity->second;
      fact.snapshot = value.object;
      fact.type = value.runtime_descriptor;
    }
    constants_.insert("metadata " + operation + " [" + metadata.dependency + "]");
    return fact;
  }
  Fact ClassLiteral(const Fact& literal) {
    const std::string& descriptor = literal.literal_class;
    const SnapshotMethod context{literal.literal_owner, {}, {}};
    const std::string key = context.owner + ":" + descriptor;
    if (const auto found = class_literals_.find(key); found != class_literals_.end()) return found->second;
    SnapshotMetadata metadata;
    std::string error;
    if (!resolver_.resolve_class ||
        !resolver_.resolve_class(context, descriptor, &metadata, &error))
      throw std::runtime_error("bootstrap Class literal resolution failed for " + descriptor + ": " + error);
    if (!metadata.value.object || metadata.value.runtime_descriptor != "Ljava/lang/Class;")
      throw std::runtime_error("Class literal did not resolve to a nonnull Class: " + descriptor);
    const Fact fact = MetadataFact(metadata, "Ljava/lang/Class;", "const-class " + descriptor);
    class_literals_.emplace(key, fact);
    return fact;
  }
  bool ClassMetadata(Node& node, State& state, const SnapshotMethod& method,
                     const Signature& signature, const Fact& receiver, bool is_static) {
    const bool object_class = method.owner == "Ljava/lang/Object;" &&
      method.name == "getClass" && method.descriptor == "()Ljava/lang/Class;";
    const bool class_method = method.owner == "Ljava/lang/Class;";
    if (!object_class && !class_method) return false;
    const bool boolean_query = (method.name == "isPrimitive" || method.name == "isArray") &&
      method.descriptor == "()Z";
    const bool name_query = method.name == "getName" && method.descriptor == "()Ljava/lang/String;";
    const bool loader_query = method.name == "getClassLoader" &&
      method.descriptor == "()Ljava/lang/ClassLoader;";
    if (is_static || (!object_class && !boolean_query && !name_query && !loader_query))
      throw std::runtime_error("unsupported public Class metadata operation " + MethodName(method));
    const Fact concrete = !receiver.literal_class.empty() ? ClassLiteral(receiver) : receiver;
    if (concrete.kind != Kind::Object || !concrete.snapshot ||
        (class_method && concrete.type != "Ljava/lang/Class;"))
      throw std::runtime_error("Class metadata depends on an incoming or unresolved receiver: " + MethodName(method));
    const auto key = std::make_pair(concrete.snapshot, MethodName(method));
    auto found = metadata_values_.find(key);
    if (found == metadata_values_.end()) {
      SnapshotMetadata metadata;
      std::string error;
      if (!resolver_.read_class_metadata ||
          !resolver_.read_class_metadata(concrete.snapshot, method, &metadata, &error))
        throw std::runtime_error("bootstrap Class metadata resolution failed for " + MethodName(method) + ": " + error);
      const Fact fact = MetadataFact(metadata, signature.result, MethodName(method));
      if (object_class && (fact.kind != Kind::Object || fact.type != "Ljava/lang/Class;"))
        throw std::runtime_error("Object.getClass did not resolve to a nonnull Class");
      if (name_query && (fact.kind != Kind::Object || fact.type != "Ljava/lang/String;"))
        throw std::runtime_error("Class.getName did not resolve to a nonnull String");
      found = metadata_values_.emplace(key, fact).first;
    }
    Materialize(node, state, node.frame->result, found->second);
    Next(node, state);
    return true;
  }
  Fact IntrinsicStatic(const SnapshotField& field) {
    Fact fact;
    if (field.owner == "Landroid/text/TextUtils;" && field.name == "CHAR_SEQUENCE_CREATOR") {
      fact.kind = Kind::Object; fact.creator = "CharSequence";
    } else if (field.name == "CREATOR" &&
               (field.owner == "Landroid/os/LocaleList;" || field.owner == "Landroid/graphics/Rect;" ||
                field.owner == "Landroid/content/pm/SharedLibraryInfo;" ||
                field.owner == "Lcom/android/internal/content/LibraryAlignmentInfo;")) {
      fact.kind = Kind::Object; fact.creator = field.owner;
    } else if (field.descriptor == "Lcom/android/internal/util/Parcelling$BuiltIn$ForBoolean;" ||
               field.descriptor == "Lcom/android/internal/util/Parcelling$BuiltIn$ForStringSet;") {
      fact.kind = Kind::Object; fact.type = field.descriptor;
    }
    if (fact.kind == Kind::Object) {
      fact.field = FieldName(field);
      if (fact.type.empty()) fact.type = field.descriptor;
      constants_.insert("intrinsic field " + FieldKey(field));
    }
    return fact;
  }
  void Materialize(Node& node, State& state, uint32_t destination, const Fact& fact) {
    state[destination] = fact;
    Add(node, Op::Const, destination, 0, 0, fact.kind == Kind::Constant ? fact.number : 1);
  }
  void Copy(Node& node, State& state, uint32_t destination, uint32_t source) {
    const Fact fact = GetFact(state, source);
    if (fact.kind == Kind::Uninitialized) throw std::runtime_error("use of uninitialized DEX register");
    state[destination] = fact;
    Add(node, Op::Move, destination, source);
  }
  void LabelOrigin(const Fact& fact, const SnapshotField& field) {
    if (fact.origin != kNone) {
      auto& origin = *nodes_.at(fact.origin);
      const std::string label = FieldName(field);
      if (origin.inferred_field.empty()) origin.inferred_field = label;
    }
  }
  std::vector<uint32_t> InvokeRegisters(const Node& node) const {
    const uint8_t opcode = static_cast<uint8_t>(Word(node));
    const uint16_t first = Word(node);
    std::vector<uint32_t> registers;
    if (opcode >= 0x74 && opcode <= 0x78) {
      const uint32_t count = first >> 8;
      const uint32_t start = Word(node, 4);
      if (count > parcel_program::kMaxRegisters) throw std::runtime_error("invoke argument bound exceeded");
      for (uint32_t i = 0; i < count; ++i) registers.push_back(Register(node, start + i));
    } else {
      const uint32_t count = first >> 12;
      if (count > 5) throw std::runtime_error("invalid short invoke register count");
      const uint16_t values = Word(node, 4);
      for (uint32_t i = 0; i < count; ++i) {
        const uint32_t local = i == 4 ? (first >> 8) & 15 : (values >> (i * 4)) & 15;
        registers.push_back(Register(node, local));
      }
    }
    return registers;
  }
  bool Compare(Op op, int64_t left, int64_t right) const {
    switch (op) {
      case Op::Eq: return left == right;
      case Op::Ne: return left != right;
      case Op::Lt: return left < right;
      case Op::Ge: return left >= right;
      case Op::Gt: return left > right;
      case Op::Le: return left <= right;
      default: throw std::runtime_error("invalid branch predicate");
    }
  }
  bool Presence(const Fact& fact, int64_t* value) const {
    if (fact.kind == Kind::Constant) { *value = fact.number; return true; }
    if (fact.kind == Kind::Object) { *value = 1; return true; }
    return false;
  }
  void Branch(Node& node, State& state, Op op, uint32_t left, uint32_t right, size_t target_pc) {
    const Fact a = GetFact(state, left), b = GetFact(state, right);
    const auto allowed = [](const Fact& fact) {
      return fact.kind == Kind::Constant || fact.kind == Kind::Number ||
             fact.kind == Kind::Object || fact.kind == Kind::WireObject;
    };
    if (!allowed(a) || !allowed(b)) throw std::runtime_error("branch depends on an unsupported or uninitialized Java value");
    if ((a.kind == Kind::Object || a.kind == Kind::WireObject || b.kind == Kind::Object || b.kind == Kind::WireObject) &&
        ((op != Op::Eq && op != Op::Ne) ||
         !((a.kind == Kind::Constant && a.number == 0) || (b.kind == Kind::Constant && b.number == 0))))
      throw std::runtime_error("only null comparisons are supported for objects");
    int64_t av = 0, bv = 0;
    if (Presence(a, &av) && Presence(b, &bv)) {
      Edge(node, NodeAt(node.frame, Compare(op, av, bv) ? target_pc :
                        node.pc + node.frame->sizes.at(node.pc)), state);
      return;
    }
    const uint32_t target = NodeAt(node.frame, target_pc);
    Add(node, op, 0, left, right);
    node.actions.back().target_node = target;
    Offer(target, state);
    Next(node, state);
  }

  void Read(Node& node, State& state, Op op, const std::string& type,
            uint32_t flags = 0, const std::string& field = {}) {
    Fact fact = ObjectType(type) ? Fact{} : Numeric();
    if (ObjectType(type)) { fact.kind = Kind::WireObject; fact.type = type; }
    fact.origin = node.id;
    state[node.frame->result] = fact;
    Add(node, op, node.frame->result);
    node.actions.back().instruction.flags = flags;
    if (!field.empty()) node.actions.back().instruction.field = field;
  }
  void TypedRead(Node& node, State& state, const Fact& creator) {
    if (creator.creator != "Landroid/os/LocaleList;" && creator.creator != "Landroid/graphics/Rect;")
      throw std::runtime_error("unsupported typed Parcel creator " + creator.creator);
    const uint32_t presence = Scratch(node, 0);
    Add(node, Op::ReadBoolean, presence);
    Add(node, Op::Const, node.frame->result, 0, 0, 0);
    Add(node, Op::Eq, 0, presence, zero_);
    const size_t branch = node.actions.size() - 1;
    Read(node, state, creator.creator == "Landroid/graphics/Rect;" ? Op::ReadRect : Op::ReadString8,
         creator.creator);
    node.actions[branch].target_local = static_cast<uint32_t>(node.actions.size());
  }
  void EmptyTest(Node& node, State& state, uint32_t object) {
    const Fact fact = GetFact(state, object);
    if (fact.kind != Kind::WireObject)
      throw std::runtime_error("collection emptiness must derive from an incoming container");
    const uint32_t length = Scratch(node, 0);
    Add(node, Op::ArrayLength, length, object);
    Add(node, Op::Const, node.frame->result, 0, 0, 0);
    Add(node, Op::Ne, 0, length, zero_);
    const size_t branch = node.actions.size() - 1;
    Add(node, Op::Const, node.frame->result, 0, 0, 1);
    node.actions[branch].target_local = static_cast<uint32_t>(node.actions.size());
    state[node.frame->result] = Numeric();
  }
  void Inline(Node& node, State& state, const SnapshotMethod& method,
              const std::vector<uint32_t>& args, bool is_static) {
    if (!node.callee) node.callee = NewFrame(method, node.frame, &node);
    Frame& child = *node.callee;
    if (MethodName(child.method.key) != MethodName(method) || child.method.is_static != is_static ||
        args.size() != child.method.input_words)
      throw std::runtime_error("reader helper target or calling convention changed during analysis");
    State enter = state;
    for (uint32_t i = 0; i < child.method.register_count; ++i) enter.erase(child.base + i);
    enter.erase(child.result);
    const uint32_t first = child.base + child.method.register_count - child.method.input_words;
    for (size_t i = 0; i < args.size(); ++i) {
      const Fact fact = GetFact(state, args[i]);
      enter[first + static_cast<uint32_t>(i)] = fact;
      if (fact.kind == Kind::HighWord) Add(node, Op::Const, first + static_cast<uint32_t>(i));
      else {
        if (fact.kind == Kind::Uninitialized) throw std::runtime_error("uninitialized helper argument");
        Add(node, Op::Move, first + static_cast<uint32_t>(i), args[i]);
      }
    }
    Edge(node, NodeAt(&child, 0), enter);
  }
  bool FactoryResult(Node& node, State& state, const SnapshotMethod& method,
                     const std::vector<uint32_t>& args) {
    for (uint32_t arg : args) {
      const auto fact = GetFact(state, arg);
      if (fact.kind != Kind::Constant && fact.kind != Kind::Object) return false;
    }
    // Only capture a non-Parcel factory result assigned directly to a known
    // real receiver's object field. Arbitrary Java results are never guessed.
    size_t pc = node.pc + node.frame->sizes.at(node.pc);
    const auto& code = node.frame->method.bytecode;
    if (!node.frame->sizes.count(pc) || code[pc] != 0x0c) return false;
    const uint32_t result_local = code[pc + 1];
    pc += node.frame->sizes.at(pc);
    if (node.frame->sizes.count(pc) && code[pc] == 0x1f) pc += node.frame->sizes.at(pc);
    if (!node.frame->sizes.count(pc) || code[pc] != 0x5b || (code[pc + 1] & 15) != result_local)
      return false;
    Node probe; probe.frame = node.frame; probe.pc = pc;
    const auto field = Field(probe, Word(probe, 2), false);
    const Fact target = GetFact(state, Register(probe, code[pc + 1] >> 4));
    if (target.kind != Kind::Object || !target.snapshot || !ObjectType(field.descriptor)) return false;
    const Fact result = Snapshot(field, target);
    Materialize(node, state, node.frame->result, result);
    constants_.insert("factory result " + FieldKey(field) + " from " + MethodName(method));
    return true;
  }
  void Invoke(Node& node, State& state, uint8_t opcode) {
    SnapshotMethod method;
    std::string error;
    if (!source_.method_reference(node.frame->method.unit, Word(node, 2), &method, &error))
      throw std::runtime_error("unresolved invoke reference: " + error);
    const auto signature = ParseSignature(method.descriptor);
    const bool is_static = opcode == 0x71 || opcode == 0x77;
    const bool virtual_call = opcode == 0x6e || opcode == 0x72 || opcode == 0x74 || opcode == 0x78;
    const auto args = InvokeRegisters(node);
    if (args.size() != signature.words + (is_static ? 0 : 1))
      throw std::runtime_error("invoke argument count disagrees with method descriptor");
    state.erase(node.frame->result);
    const Fact receiver = is_static ? Fact{} : GetFact(state, args.front());
    bool has_parcel = false;
    for (uint32_t arg : args) if (GetFact(state, arg).kind == Kind::Parcel) has_parcel = true;
    if (method.owner == kParcel) {
      if (is_static || receiver.kind != Kind::Parcel)
        throw std::runtime_error("Parcel operation uses an unproven Parcel receiver");
      const std::map<std::string, Op> reads = {
        {"readInt()I", Op::ReadI32}, {"readLong()J", Op::ReadI64},
        {"readFloat()F", Op::ReadI32}, {"readDouble()D", Op::ReadI64},
        {"readBoolean()Z", Op::ReadBoolean}, {"readString8()Ljava/lang/String;", Op::ReadString8},
        {"readString()Ljava/lang/String;", Op::ReadString16}, {"readString16()Ljava/lang/String;", Op::ReadString16},
        {"createString8Array()[Ljava/lang/String;", Op::ReadString8Array},
        {"createStringArray()[Ljava/lang/String;", Op::ReadString16Array},
        {"createString16Array()[Ljava/lang/String;", Op::ReadString16Array},
        {"createIntArray()[I", Op::ReadIntArray}, {"createLongArray()[J", Op::ReadLongArray},
        {"createByteArray()[B", Op::ReadByteArray},
      };
      const auto primitive = reads.find(method.name + method.descriptor);
      if (primitive != reads.end()) Read(node, state, primitive->second, signature.result);
      else if (method.name == "readBundle" &&
               (method.descriptor == "()Landroid/os/Bundle;" ||
                method.descriptor == "(Ljava/lang/ClassLoader;)Landroid/os/Bundle;"))
        Read(node, state, Op::Bundle, signature.result, parcel_program::kBundleHasIntent);
      else if (method.name == "readTypedObject" &&
               method.descriptor == "(Landroid/os/Parcelable$Creator;)Ljava/lang/Object;")
        TypedRead(node, state, GetFact(state, args.at(1)));
      else if ((method.name == "createTypedArrayList" &&
                method.descriptor == "(Landroid/os/Parcelable$Creator;)Ljava/util/ArrayList;") ||
               (method.name == "createTypedArray" &&
                method.descriptor == "(Landroid/os/Parcelable$Creator;)[Ljava/lang/Object;"))
        Read(node, state, Op::EmptyList, signature.result);
      else if (method.name == "readSparseArray" &&
               (method.descriptor == "(Ljava/lang/ClassLoader;)Landroid/util/SparseArray;" ||
                method.descriptor == "(Ljava/lang/ClassLoader;Ljava/lang/Class;)Landroid/util/SparseArray;"))
        Read(node, state, Op::EmptyList, signature.result);
      else throw std::runtime_error("unsupported Parcel operation " + MethodName(method));
      Next(node, state); return;
    }
    if (ClassMetadata(node, state, method, signature, receiver, is_static)) return;
    if (virtual_call && receiver.snapshot) {
      SnapshotMethod resolved;
      if (!resolver_.resolve_virtual ||
          !resolver_.resolve_virtual(receiver.snapshot, method, &resolved, &error))
        throw std::runtime_error("concrete helper dispatch failed for " + MethodName(method) + ": " + error);
      if (resolved.name != method.name || resolved.descriptor != method.descriptor)
        throw std::runtime_error("concrete helper resolution changed the method signature");
      constants_.insert("dispatch " + MethodName(method) + "=>" + MethodName(resolved));
      method = std::move(resolved);
      if (ClassMetadata(node, state, method, signature, receiver, is_static)) return;
    }
    if (method.name == "createFromParcel" &&
        method.descriptor == "(Landroid/os/Parcel;)Ljava/lang/Object;" &&
        receiver.creator == "CharSequence" && has_parcel) {
      Read(node, state, Op::PlainCharSequence, "Ljava/lang/CharSequence;"); Next(node, state); return;
    }
    if (method.name == "unparcel" && has_parcel &&
        ((receiver.type == "Lcom/android/internal/util/Parcelling$BuiltIn$ForBoolean;" &&
          method.descriptor == "(Landroid/os/Parcel;)Ljava/lang/Boolean;") ||
         (receiver.type == "Lcom/android/internal/util/Parcelling$BuiltIn$ForStringSet;" &&
          method.descriptor == "(Landroid/os/Parcel;)Ljava/util/Set;"))) {
      Read(node, state, receiver.type.find("ForBoolean;") != std::string::npos ? Op::NullableBoolean : Op::String16Set,
           signature.result); Next(node, state); return;
    }
    if (method.owner == "Ljava/util/Set;" && method.name == "isEmpty" && method.descriptor == "()Z") {
      EmptyTest(node, state, args.front()); Next(node, state); return;
    }
    if (!is_static && receiver.kind == Kind::Object &&
        method.owner == "Landroid/graphics/Rect;" && method.name == "readFromParcel" &&
        method.descriptor == "(Landroid/os/Parcel;)V" && has_parcel) {
      const bool capture = receiver.field == "WindowConfiguration.mBounds";
      Read(node, state, Op::ReadRect, "Landroid/graphics/Rect;",
           capture ? parcel_program::kCaptureRect : 0, receiver.field);
      state.erase(node.frame->result);
      Next(node, state); return;
    }
    if (!has_parcel) {
      const bool trivial_constructor = method.name == "<init>" &&
        ((method.owner == "Ljava/lang/Object;" && method.descriptor == "()V") ||
         (method.owner == "Ljava/util/UUID;" && method.descriptor == "(JJ)V") ||
         (method.owner == "Landroid/util/ArrayMap;" &&
          (method.descriptor == "()V" || method.descriptor == "(I)V")));
      if (trivial_constructor) { Next(node, state); return; }
      const bool discarded_object =
        (method.owner == "Landroid/os/storage/StorageManager;" && method.name == "convert" &&
         method.descriptor == "(Ljava/util/UUID;)Ljava/lang/String;") ||
        (method.owner == "Landroid/os/LocaleList;" && method.name == "get" &&
         method.descriptor == "(I)Ljava/util/Locale;") ||
        (method.owner == "Landroid/util/ArrayMap;" && method.name == "put" &&
         method.descriptor == "(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;");
      if (discarded_object) {
        Fact ignored; ignored.kind = Kind::Opaque; ignored.type = signature.result;
        Materialize(node, state, node.frame->result, ignored);
        Next(node, state); return;
      }
      if (is_static && signature.parameters.empty() && !ObjectType(signature.result) && signature.result != "V") {
        SnapshotValue value;
        const auto previous = static_values_.find(MethodName(method));
        if (previous != static_values_.end()) value = previous->second;
        else {
          if (!resolver_.read_static || !resolver_.read_static(method, &value, &error) ||
              value.kind == SnapshotValue::Kind::Object)
            throw std::runtime_error("bootstrap static gate resolution failed for " + MethodName(method) + ": " + error);
          static_values_.emplace(MethodName(method), value);
        }
        Materialize(node, state, node.frame->result, Constant(SignedBits(value.bits)));
        constants_.insert("static " + MethodName(method) + "=bits(" + std::to_string(value.bits) + ")");
        Next(node, state); return;
      }
      if (is_static && ObjectType(signature.result) && FactoryResult(node, state, method, args)) {
        Next(node, state); return;
      }
    }
    if (virtual_call) {
      if (receiver.kind != Kind::Object)
        throw std::runtime_error("helper dispatch depends on incoming or opaque object: " + MethodName(method));
      if (!receiver.snapshot && receiver.type != method.owner) {
        throw std::runtime_error("helper receiver type is not proven exact: " + MethodName(method));
      }
    }
    Inline(node, state, method, args, is_static);
  }

  void Transfer(Node& node) {
    State state = node.input;
    action_count_ -= node.actions.size();
    node.actions.clear();
    const uint16_t first = Word(node);
    const uint8_t opcode = static_cast<uint8_t>(first);
    const uint32_t aa = first >> 8, a = aa & 15, b = aa >> 4;
    const auto reg = [&](uint32_t local) { return Register(node, local); };
    if (opcode >= 0x01 && opcode <= 0x09) {
      const unsigned form = (opcode - 1) % 3;
      const uint32_t destination = reg(form == 0 ? a : form == 1 ? aa : Word(node, 2));
      const uint32_t source = reg(form == 0 ? b : Word(node, form == 1 ? 2 : 4));
      Copy(node, state, destination, source);
      if (opcode >= 0x04 && opcode <= 0x06) {
        if (destination + 1 >= node.frame->base + node.frame->method.register_count)
          throw std::runtime_error("wide move exceeds register frame");
        Fact high; high.kind = Kind::HighWord; state[destination + 1] = high;
        Add(node, Op::Const, destination + 1);
      }
      Next(node, state); return;
    }
    if (opcode >= 0x0a && opcode <= 0x0c) {
      auto preceding = node.frame->sizes.find(node.pc);
      if (preceding == node.frame->sizes.begin())
        throw std::runtime_error("move-result does not immediately follow an invoke");
      --preceding;
      const uint8_t previous_op = node.frame->method.bytecode[preceding->first];
      if (!((previous_op >= 0x6e && previous_op <= 0x72) ||
            (previous_op >= 0x74 && previous_op <= 0x78)))
        throw std::runtime_error("move-result does not immediately follow an invoke");
      Copy(node, state, reg(aa), node.frame->result);
      if (opcode == 0x0b) {
        Fact high; high.kind = Kind::HighWord; state[reg(aa + 1)] = high;
        Add(node, Op::Const, reg(aa + 1));
      }
      Next(node, state); return;
    }
    if (opcode >= 0x0e && opcode <= 0x11) {
      const auto& type = node.frame->signature.result;
      const uint8_t expected = type == "V" ? 0x0e : ObjectType(type) ? 0x11 :
                               type == "J" || type == "D" ? 0x10 : 0x0f;
      if (opcode != expected) throw std::runtime_error("return opcode does not match method signature");
      if (node.frame->parent) {
        Node& caller = *node.frame->caller;
        if (opcode != 0x0e) Copy(node, state, caller.frame->result, reg(aa));
        else state.erase(caller.frame->result);
        Edge(node, NodeAt(caller.frame, caller.pc + caller.frame->sizes.at(caller.pc)), state);
      } else Add(node, Op::Halt);
      return;
    }
    if (opcode >= 0x12 && opcode <= 0x19) {
      int64_t value = 0;
      const uint32_t destination = reg(opcode == 0x12 ? a : aa);
      if (opcode == 0x12) value = b < 8 ? b : static_cast<int64_t>(b) - 16;
      else if (opcode == 0x13 || opcode == 0x16) value = static_cast<int16_t>(Word(node, 2));
      else if (opcode == 0x14 || opcode == 0x17) value = Signed32(Word32(node, 2));
      else if (opcode == 0x15) value = Signed32(uint32_t{Word(node, 2)} << 16);
      else if (opcode == 0x18) value = SignedBits(uint64_t{Word32(node, 2)} | (uint64_t{Word32(node, 6)} << 32));
      else value = SignedBits(uint64_t{Word(node, 2)} << 48);
      Materialize(node, state, destination, Constant(value));
      if (opcode >= 0x16) {
        if (destination + 1 >= node.frame->base + node.frame->method.register_count)
          throw std::runtime_error("wide constant exceeds register frame");
        Fact high; high.kind = Kind::HighWord; state[destination + 1] = high;
        Add(node, Op::Const, destination + 1);
      }
      Next(node, state); return;
    }
    if (opcode == 0x1c) {
      if (!node.object_identity) node.object_identity = ++identities_;
      Fact object;
      object.kind = Kind::Object;
      object.identity = node.object_identity;
      object.type = "Ljava/lang/Class;";
      object.literal_class = Type(node, Word(node, 2));
      object.literal_owner = node.frame->method.key.owner;
      // Resolve only when metadata is actually required. A Class argument to
      // an already modeled Parcel primitive does not need another JNI query.
      Materialize(node, state, reg(aa), object);
      Next(node, state); return;
    }
    if (opcode == 0x1a || opcode == 0x1b || opcode == 0x22) {
      if (!node.object_identity) node.object_identity = ++identities_;
      Fact object; object.kind = Kind::Object; object.identity = node.object_identity;
      object.type = opcode == 0x22 ? Type(node, Word(node, 2)) : "Ljava/lang/String;";
      Materialize(node, state, reg(aa), object);
      Next(node, state); return;
    }
    if (opcode == 0x1f) {
      const auto old = GetFact(state, reg(aa));
      if (old.kind == Kind::Uninitialized) throw std::runtime_error("cast of uninitialized register");
      if (old.kind == Kind::WireObject || old.kind == Kind::Opaque) state[reg(aa)].type = Type(node, Word(node, 2));
      Next(node, state); return;
    }
    if (opcode == 0x1d || opcode == 0x1e) {
      if (GetFact(state, reg(aa)).kind != Kind::Object)
        throw std::runtime_error("monitor receiver is not a proven bootstrap object");
      Next(node, state); return;
    }
    if (opcode == 0x21) {
      if (GetFact(state, reg(b)).kind != Kind::WireObject)
        throw std::runtime_error("array-length is not derived from incoming array");
      Add(node, Op::ArrayLength, reg(a), reg(b)); state[reg(a)] = Numeric();
      Next(node, state); return;
    }
    if (opcode >= 0x28 && opcode <= 0x2a) {
      const int64_t distance = opcode == 0x28 ? static_cast<int8_t>(aa) :
                               opcode == 0x29 ? static_cast<int16_t>(Word(node, 2)) : Signed32(Word32(node, 2));
      Edge(node, NodeAt(node.frame, BranchPc(node, distance)), state); return;
    }
    if (opcode >= 0x32 && opcode <= 0x3d) {
      static constexpr Op comparisons[] = {Op::Eq, Op::Ne, Op::Lt, Op::Ge, Op::Gt, Op::Le};
      const bool with_zero = opcode >= 0x38;
      Branch(node, state, comparisons[(opcode - 0x32) % 6], reg(with_zero ? aa : a),
             with_zero ? zero_ : reg(b), BranchPc(node, static_cast<int16_t>(Word(node, 2))));
      return;
    }
    if (opcode >= 0x52 && opcode <= 0x66) {
      const bool is_static = opcode >= 0x60;
      const bool store = opcode >= 0x59 && opcode <= 0x5f;
      const auto field = Field(node, Word(node, 2), is_static);
      if (is_static) {
        Fact fact = IntrinsicStatic(field);
        if (fact.kind == Kind::Uninitialized) fact = Snapshot(field, {});
        Materialize(node, state, reg(aa), fact);
      } else {
        const Fact receiver = GetFact(state, reg(b));
        const uint32_t slot = FieldSlot(receiver, field);
        if (store) {
          const Fact value = GetFact(state, reg(a));
          LabelOrigin(value, field);
          Copy(node, state, slot, reg(a));
          state[slot].field = FieldName(field);
        } else {
          if (!state.count(slot)) {
            const Fact fact = Snapshot(field, receiver);
            Materialize(node, state, slot, fact);
          }
          Copy(node, state, reg(a), slot);
        }
      }
      if (opcode == 0x53 || opcode == 0x61) {
        const uint32_t high_slot = reg((is_static ? aa : a) + 1);
        Fact high; high.kind = Kind::HighWord; state[high_slot] = high;
        Add(node, Op::Const, high_slot);
      }
      Next(node, state); return;
    }
    if ((opcode >= 0x6e && opcode <= 0x72) || (opcode >= 0x74 && opcode <= 0x78)) {
      Invoke(node, state, opcode); return;
    }
    if (opcode == 0x81 || opcode == 0x84) {
      const Fact source = GetFact(state, reg(b));
      if (source.kind != Kind::Number && source.kind != Kind::Constant)
        throw std::runtime_error("unsupported primitive conversion input");
      if (opcode == 0x84) {
        Add(node, Op::AddImm, reg(a), reg(b));
        state[reg(a)] = source.kind == Kind::Constant ? Constant(Signed32(static_cast<uint32_t>(source.number))) : Numeric();
      } else {
        Copy(node, state, reg(a), reg(b));
        Fact high; high.kind = Kind::HighWord; state[reg(a + 1)] = high;
        Add(node, Op::Const, reg(a + 1));
      }
      Next(node, state); return;
    }
    if (opcode == 0x90 || opcode == 0x91 || opcode == 0xb0 || opcode == 0xb1 ||
        opcode == 0xd0 || opcode == 0xd5 || opcode == 0xd6 || opcode == 0xd7 ||
        opcode == 0xd8 || opcode == 0xdd || opcode == 0xde || opcode == 0xdf) {
      const bool literal = opcode >= 0xd0;
      const bool short_literal = opcode >= 0xd8;
      const bool two_address = opcode == 0xb0 || opcode == 0xb1;
      const uint32_t destination = reg(literal ? (short_literal ? aa : a) : (two_address ? a : aa));
      const uint32_t left = reg(literal ? (short_literal ? Word(node, 2) & 255 : b) :
                                (two_address ? a : Word(node, 2) & 255));
      const Fact left_fact = GetFact(state, left);
      if (left_fact.kind != Kind::Constant && left_fact.kind != Kind::Number)
        throw std::runtime_error("arithmetic input is not a wire number");
      if (literal) {
        const int64_t immediate = short_literal ? static_cast<int8_t>(Word(node, 2) >> 8) :
                                                 static_cast<int16_t>(Word(node, 2));
        const Op operation = opcode == 0xd5 || opcode == 0xdd ? Op::AndImm :
                             opcode == 0xd6 || opcode == 0xde ? Op::OrImm :
                             opcode == 0xd7 || opcode == 0xdf ? Op::XorImm : Op::AddImm;
        Add(node, operation, destination, left, 0, immediate);
        if (left_fact.kind == Kind::Constant) {
          const uint32_t x = static_cast<uint32_t>(left_fact.number), y = static_cast<uint32_t>(immediate);
          state[destination] = Constant(Signed32(operation == Op::AndImm ? x & y :
                                     operation == Op::OrImm ? x | y : operation == Op::XorImm ? x ^ y : x + y));
        } else state[destination] = Numeric();
      } else {
        const uint32_t right = reg(two_address ? b : Word(node, 2) >> 8);
        const Fact right_fact = GetFact(state, right);
        if (right_fact.kind != Kind::Constant && right_fact.kind != Kind::Number)
          throw std::runtime_error("arithmetic input is not a wire number");
        const bool subtract = opcode == 0x91 || opcode == 0xb1;
        Add(node, subtract ? Op::Sub : Op::Add, destination, left, right);
        if (left_fact.kind == Kind::Constant && right_fact.kind == Kind::Constant) {
          const uint32_t x = static_cast<uint32_t>(left_fact.number), y = static_cast<uint32_t>(right_fact.number);
          state[destination] = Constant(Signed32(subtract ? x - y : x + y));
        } else state[destination] = Numeric();
      }
      Next(node, state); return;
    }
    if (opcode == 0 && first == 0) { Next(node, state); return; }
    std::ostringstream unsupported;
    unsupported << "unsupported reachable DEX opcode 0x" << std::hex << unsigned(opcode);
    throw std::runtime_error(unsupported.str());
  }

  const ParcelBytecodeSource& source_;
  const ParcelCompileResolver& resolver_;
  uint32_t registers_ = 0;
  uint32_t zero_ = 0;
  uint32_t identities_ = 0;
  size_t method_bytes_ = 0;
  size_t state_facts_ = 0;
  size_t action_count_ = 0;
  std::vector<std::unique_ptr<Frame>> frames_;
  std::vector<std::unique_ptr<Node>> nodes_;
  std::deque<uint32_t> work_;
  std::map<std::pair<uint32_t, std::string>, uint32_t> fields_;
  std::map<std::pair<SnapshotObjectId, std::string>, Fact> snapshots_;
  std::map<std::pair<SnapshotObjectId, std::string>, Fact> metadata_values_;
  std::map<std::string, Fact> class_literals_;
  std::map<SnapshotObjectId, uint32_t> snapshot_identities_;
  std::map<std::string, SnapshotValue> static_values_;
  std::set<std::string> sources_;
  std::set<std::string> constants_;
};

}  // namespace

bool CompileParcelReader(const ParcelBytecodeSource& source, const ParcelCompileResolver& resolver,
                         const SnapshotMethod& method, SnapshotObjectId receiver,
                         CompiledParcelReader* result, std::string* error) {
  if (!result) { if (error) *error = "null compiled reader output"; return false; }
  try {
    Compiler compiler(source, resolver);
    auto compiled = compiler.Compile(method, receiver);
    *result = std::move(compiled);
    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

}  // namespace execapp
