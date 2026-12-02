#include "bootstrap/lief_catalog.h"

#include <LIEF/DEX.hpp>
#include <LIEF/DEX/Type.hpp>
#include <LIEF/DEX/instructions.hpp>

#include <climits>
#include <exception>
#include <iomanip>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace execapp {
namespace {

constexpr size_t kMaxImageBytes = 64u * 1024u * 1024u;
constexpr size_t kMaxRetainedBytes = 512u * 1024u * 1024u;
constexpr size_t kMaxImages = 32;
constexpr size_t kMaxDescriptorBytes = 65536;

bool Fail(std::string* error, const std::string& reason) {
    if (error) *error = "LIEF catalog: " + reason;
    return false;
}

bool ClassDescriptor(const std::string& value) {
    return value.size() >= 3 && value.size() <= kMaxDescriptorBytes &&
           value.front() == 'L' && value.back() == ';' &&
           value.find('\0') == std::string::npos;
}

bool TypeDescriptor(const LIEF::DEX::Type& type, std::string* result,
                    bool allow_void = false) {
    using Type = LIEF::DEX::Type;
    switch (type.type()) {
        case Type::TYPES::PRIMITIVE:
            switch (type.primitive()) {
                case Type::PRIMITIVES::VOID_T: if (!allow_void) return false; *result = "V"; break;
                case Type::PRIMITIVES::BOOLEAN: *result = "Z"; break;
                case Type::PRIMITIVES::BYTE: *result = "B"; break;
                case Type::PRIMITIVES::SHORT: *result = "S"; break;
                case Type::PRIMITIVES::CHAR: *result = "C"; break;
                case Type::PRIMITIVES::INT: *result = "I"; break;
                case Type::PRIMITIVES::LONG: *result = "J"; break;
                case Type::PRIMITIVES::FLOAT: *result = "F"; break;
                case Type::PRIMITIVES::DOUBLE: *result = "D"; break;
                default: return false;
            }
            return true;
        case Type::TYPES::CLASS:
            *result = type.cls().fullname();
            return ClassDescriptor(*result);
        case Type::TYPES::ARRAY: {
            const size_t dimensions = type.dim();
            if (dimensions == 0 || dimensions > 255) return false;
            std::string element;
            if (!TypeDescriptor(type.underlying_array_type(), &element)) return false;
            *result = std::string(dimensions, '[') + element;
            return result->size() <= kMaxDescriptorBytes;
        }
        default: return false;
    }
}

bool MethodKey(const LIEF::DEX::Method& method, SnapshotMethod* result,
               uint32_t* parameter_words = nullptr) {
    const auto* owner = method.cls();
    const auto* prototype = method.prototype();
    if (!owner || !ClassDescriptor(owner->fullname()) || method.name().empty() ||
        !prototype || !prototype->return_type()) return false;
    SnapshotMethod key{owner->fullname(), method.name(), "("};
    uint32_t words = 0;
    for (const auto& parameter : prototype->parameters_type()) {
        std::string descriptor;
        if (!TypeDescriptor(parameter, &descriptor)) return false;
        const uint32_t width = descriptor == "J" || descriptor == "D" ? 2 : 1;
        if (words > UINT16_MAX - width) return false;
        words += width;
        key.descriptor += descriptor;
        if (key.descriptor.size() > kMaxDescriptorBytes) return false;
    }
    std::string return_type;
    if (!TypeDescriptor(*prototype->return_type(), &return_type, true)) return false;
    key.descriptor += ")" + return_type;
    if (key.descriptor.size() > kMaxDescriptorBytes) return false;
    if (parameter_words) *parameter_words = words;
    *result = std::move(key);
    return true;
}

std::string ImageSource(const DexImage& image, const LIEF::DEX::Header& header) {
    std::ostringstream source;
    source << image.source_path << "!/" << image.entry_name << "#dex-sha1=";
    source << std::hex << std::setfill('0');
    for (uint8_t byte : header.signature()) source << std::setw(2) << static_cast<unsigned>(byte);
    return source.str();
}

}  // namespace

struct LiefCatalog::Impl {
    struct Unit {
        std::unique_ptr<LIEF::DEX::File> file;
        std::vector<const LIEF::DEX::Method*> methods;
        std::vector<const LIEF::DEX::Field*> fields;
        std::vector<const LIEF::DEX::Type*> types;
        std::vector<const std::string*> strings;
        std::string source_path;
        std::string entry_name;
        std::string source;
    };
    struct Definition {
        uint32_t unit;
        const LIEF::DEX::Class* cls;
    };

    std::vector<Unit> units;
    std::unordered_map<std::string, Definition> definitions;
    std::unordered_set<std::string> loading;
    ClassLoader loader;
    size_t bytes = 0;
};

LiefCatalog::LiefCatalog() : impl_(std::make_unique<Impl>()) {}
LiefCatalog::~LiefCatalog() = default;

bool LiefCatalog::AddImage(const DexImage& image, const std::string& required_class,
                           bool* contains, std::string* error) {
    if (error) error->clear();
    if (!contains) return Fail(error, "missing contains output");
    *contains = false;
    if (!required_class.empty() && !ClassDescriptor(required_class))
        return Fail(error, "required class is not an L...; descriptor");
    if (image.bytes.size() < 0x70 || image.bytes.size() > kMaxImageBytes)
        return Fail(error, "DEX image size is outside the 112-byte to 64-MiB limit");
    if (!LIEF::DEX::is_dex(image.bytes)) return Fail(error, "input is not a standard DEX image");
    const auto version = LIEF::DEX::version(image.bytes);
    if (version != 35 && version != 37 && version != 38 && version != 39)
        return Fail(error, "unsupported DEX version " + std::to_string(version));

    try {
        for (uint32_t id = 0; id < impl_->units.size(); ++id) {
            auto& unit = impl_->units[id];
            if (unit.source_path != image.source_path || unit.entry_name != image.entry_name) continue;
            // LIEF owns the original bytes. Compare through its public API;
            // do not parse another header or retain a second raw DEX copy.
            if (unit.file->raw(false) != image.bytes)
                return Fail(error, "DEX image content changed at " + image.source_path + "!/" + image.entry_name);
            if (required_class.empty()) {
                for (const auto& cls : unit.file->classes()) {
                    if (cls.index() != UINT_MAX)
                        impl_->definitions.emplace(cls.fullname(), Impl::Definition{id, &cls});
                }
            } else {
                const auto* cls = unit.file->get_class(required_class);
                if (!cls || cls->index() == UINT_MAX) return true;
                impl_->definitions.emplace(required_class, Impl::Definition{id, cls});
            }
            *contains = true;
            return true;
        }
        auto file = LIEF::DEX::Parser::parse(image.bytes, image.entry_name);
        if (!file) return Fail(error, "LIEF could not parse " + image.source_path + "!/" + image.entry_name);
        const auto& header = file->header();
        // Read these values through LIEF's parsed Header, never private DEX offsets.
        if (header.endian_tag() != 0x12345678)
            return Fail(error, "only little-endian DEX images are supported");
        if (header.header_size() != 0x70 || header.file_size() != image.bytes.size())
            return Fail(error, "DEX header/file size mismatch or truncated image");
        if (file->version() != version || header.magic().back() != 0)
            return Fail(error, "inconsistent DEX version header");
        if (file->strings().size() != header.strings().second ||
            file->types().size() != header.types().second ||
            file->prototypes().size() != header.prototypes().second ||
            file->fields().size() != header.fields().second ||
            file->methods().size() != header.methods().second)
            return Fail(error, "LIEF returned incomplete DEX reference pools");

        std::vector<const LIEF::DEX::Class*> definitions;
        std::unordered_set<size_t> class_indices;
        std::unordered_set<std::string> class_names;
        for (const auto& cls : file->classes()) {
            // LIEF also creates placeholder classes for external references.
            if (cls.index() == UINT_MAX) continue;
            if (cls.index() >= header.classes().second || !ClassDescriptor(cls.fullname()) ||
                !class_indices.insert(cls.index()).second || !class_names.insert(cls.fullname()).second)
                return Fail(error, "invalid or duplicate DEX class definition");
            definitions.push_back(&cls);
        }
        if (definitions.size() != header.classes().second)
            return Fail(error, "LIEF returned incomplete DEX class definitions");
        if (!required_class.empty() && class_names.find(required_class) == class_names.end()) return true;
        if (impl_->units.size() >= kMaxImages)
            return Fail(error, "retained DEX image count exceeds 32");
        if (image.bytes.size() > kMaxRetainedBytes - impl_->bytes)
            return Fail(error, "retained DEX bytes exceed 512 MiB");

        Impl::Unit unit;
        unit.source_path = image.source_path;
        unit.entry_name = image.entry_name;
        unit.source = ImageSource(image, header);
        unit.methods.resize(header.methods().second, nullptr);
        for (const auto& method : file->methods()) {
            if (method.index() >= unit.methods.size() || unit.methods[method.index()])
                return Fail(error, "invalid or duplicate DEX method pool index");
            unit.methods[method.index()] = &method;
        }
        unit.fields.resize(header.fields().second, nullptr);
        for (const auto& field : file->fields()) {
            if (field.index() >= unit.fields.size() || unit.fields[field.index()])
                return Fail(error, "invalid or duplicate DEX field pool index");
            unit.fields[field.index()] = &field;
        }
        for (const auto& type : file->types()) unit.types.push_back(&type);
        for (const auto& string : file->strings()) unit.strings.push_back(&string);
        unit.file = std::move(file);
        const uint32_t id = static_cast<uint32_t>(impl_->units.size());
        impl_->units.push_back(std::move(unit));
        impl_->bytes += image.bytes.size();
        for (const auto* cls : definitions) {
            // Lazy discovery scans from the start for each requested class.
            // Incidental classes in this later unit must not bypass an earlier
            // definition in an image skipped for a different request.
            if (required_class.empty() || cls->fullname() == required_class)
                impl_->definitions.emplace(cls->fullname(), Impl::Definition{id, cls});
        }
        *contains = true;
        return true;
    } catch (const std::exception& exception) {
        return Fail(error, "DEX load failed: " + std::string(exception.what()));
    }
}

bool LiefCatalog::AddImage(const DexImage& image, std::string* error) {
    bool contains = false;
    return AddImage(image, "", &contains, error);
}

void LiefCatalog::SetClassLoader(ClassLoader loader) { impl_->loader = std::move(loader); }

bool LiefCatalog::FindMethod(const SnapshotMethod& key, ReaderMethod* result, std::string* error) {
    if (error) error->clear();
    if (!result || !ClassDescriptor(key.owner) || key.name.empty() || key.descriptor.empty())
        return Fail(error, "invalid method lookup or missing result");
    auto definition = impl_->definitions.find(key.owner);
    if (definition == impl_->definitions.end() && impl_->loader) {
        if (!impl_->loading.insert(key.owner).second)
            return Fail(error, "recursive class load for " + key.owner);
        struct LoadingGuard {
            std::unordered_set<std::string>& loading;
            const std::string& owner;
            ~LoadingGuard() { loading.erase(owner); }
        } guard{impl_->loading, key.owner};
        if (!impl_->loader(key.owner, error)) {
            if (!error || error->empty()) return Fail(error, "class loader failed for " + key.owner);
            return false;
        }
        definition = impl_->definitions.find(key.owner);
    }
    if (definition == impl_->definitions.end()) return Fail(error, "class definition unavailable: " + key.owner);
    for (const auto& method : definition->second.cls->methods()) {
        if (method.name() != key.name) continue;
        SnapshotMethod candidate;
        uint32_t words = 0;
        if (!MethodKey(method, &candidate, &words)) return Fail(error, "unresolved method prototype in " + key.owner);
        if (candidate.owner != key.owner || candidate.descriptor != key.descriptor) continue;
        if (method.bytecode().empty()) return Fail(error, "method has no readable bytecode: " + key.owner + "->" + key.name + key.descriptor);
        ReaderMethod reader;
        reader.key = std::move(candidate);
        reader.unit = definition->second.unit;
        reader.register_count = method.code_info().nb_registers();
        reader.is_static = method.has(LIEF::DEX::ACCESS_FLAGS::ACC_STATIC);
        reader.input_words = words + (reader.is_static ? 0 : 1);
        if (reader.input_words > reader.register_count || reader.register_count > UINT16_MAX ||
            method.bytecode().size() % 2 != 0)
            return Fail(error, "invalid method register or bytecode size");
        reader.bytecode = method.bytecode();
        reader.source = impl_->units[reader.unit].source;
        *result = std::move(reader);
        return true;
    }
    return Fail(error, "exact declared method unavailable: " + key.owner + "->" + key.name + key.descriptor);
}

bool LiefCatalog::MethodReference(uint32_t unit, uint32_t index,
                                  SnapshotMethod* result, std::string* error) const {
    if (error) error->clear();
    if (!result || unit >= impl_->units.size() || index >= impl_->units[unit].methods.size())
        return Fail(error, "method reference index is out of range");
    const auto* method = impl_->units[unit].methods[index];
    SnapshotMethod key;
    if (!method || !MethodKey(*method, &key)) return Fail(error, "unresolved method reference");
    *result = std::move(key);
    return true;
}

bool LiefCatalog::FieldReference(uint32_t unit, uint32_t index,
                                 SnapshotField* result, std::string* error) const {
    if (error) error->clear();
    if (!result || unit >= impl_->units.size() || index >= impl_->units[unit].fields.size())
        return Fail(error, "field reference index is out of range");
    const auto* field = impl_->units[unit].fields[index];
    if (!field || !field->cls() || !field->type() || !ClassDescriptor(field->cls()->fullname()))
        return Fail(error, "unresolved field reference");
    SnapshotField key{field->cls()->fullname(), field->name(), "", field->is_static()};
    if (key.name.empty() || !TypeDescriptor(*field->type(), &key.descriptor))
        return Fail(error, "unresolved field type");
    // External field references do not encode staticness; the compiler sets it
    // from the sget/sput versus iget/iput opcode before asking JNI for a value.
    *result = std::move(key);
    return true;
}

bool LiefCatalog::TypeReference(uint32_t unit, uint32_t index,
                                std::string* result, std::string* error) const {
    if (error) error->clear();
    if (!result || unit >= impl_->units.size() || index >= impl_->units[unit].types.size())
        return Fail(error, "type reference index is out of range");
    std::string descriptor;
    if (!TypeDescriptor(*impl_->units[unit].types[index], &descriptor, true))
        return Fail(error, "unresolved type reference");
    *result = std::move(descriptor);
    return true;
}

bool LiefCatalog::StringReference(uint32_t unit, uint32_t index,
                                  std::string* result, std::string* error) const {
    if (error) error->clear();
    if (!result || unit >= impl_->units.size() || index >= impl_->units[unit].strings.size())
        return Fail(error, "string reference index is out of range");
    *result = *impl_->units[unit].strings[index];
    return true;
}

size_t LiefCatalog::InstructionSize(const std::vector<uint8_t>& bytecode, size_t byte_offset) {
    if (byte_offset >= bytecode.size() || byte_offset % 2 != 0 || bytecode.size() % 2 != 0 ||
        bytecode.size() - byte_offset < 2) return 0;
    const auto* ptr = bytecode.data() + byte_offset;
    const auto* end = bytecode.data() + bytecode.size();
    const bool payload_marker = ptr[0] == LIEF::DEX::OPCODES::OP_NOP && ptr[1] != 0;
    const bool payload = LIEF::DEX::is_switch_array(ptr, end);
    if (payload_marker && (!payload || byte_offset % 4 != 0)) return 0;
    const size_t size = payload ? LIEF::DEX::switch_array_size(ptr, end)
                               : LIEF::DEX::inst_size_from_opcode(static_cast<LIEF::DEX::OPCODES>(*ptr));
    return LIEF::DEX::valid_inst_size(ptr, end, size) && size % 2 == 0 ? size : 0;
}

size_t LiefCatalog::retained_images() const { return impl_->units.size(); }
size_t LiefCatalog::retained_bytes() const { return impl_->bytes; }

}  // namespace execapp
