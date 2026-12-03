#include "backend/android17/os/bootstrap/dex/dex_catalog.hpp"

#include <aosp_dex/memory_loader.hpp>

#include <dex/class_accessor-inl.h>
#include <dex/code_item_accessors-inl.h>
#include <dex/dex_file-inl.h>
#include <dex/dex_file_exception_helpers.h>

#include <cstring>
#include <limits>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace backend::android17::os::detail {
namespace {

constexpr std::size_t max_image_bytes = 64u * 1024u * 1024u;
constexpr std::size_t max_retained_bytes = 512u * 1024u * 1024u;
constexpr std::size_t max_images = 32;
constexpr std::size_t max_units = 1024;
constexpr std::size_t max_descriptor_bytes = 65536;
constexpr std::size_t max_exception_handlers = 65536;
constexpr std::size_t max_exception_descriptor_bytes = 1024u * 1024u;

[[nodiscard]] std::unexpected<std::string> catalog_error(std::string reason) noexcept {
    return std::unexpected("AOSP DEX catalog: " + std::move(reason));
}

[[nodiscard]] bool class_descriptor(std::string_view value) noexcept {
    return value.size() >= 3 && value.size() <= max_descriptor_bytes &&
           value.front() == 'L' && value.back() == ';' &&
           value.find('\0') == std::string_view::npos;
}

[[nodiscard]] bool bounded_name(std::string_view value) noexcept {
    return !value.empty() && value.size() <= max_descriptor_bytes &&
           value.find('\0') == std::string_view::npos;
}

struct MethodDescription {
    SnapshotMethod key;
    std::uint32_t parameter_words = 0;
};

[[nodiscard]] DexCatalog::Result<MethodDescription>
describe_method(const art::DexFile& file, std::uint32_t index) noexcept {
    if (index >= file.NumMethodIds()) return catalog_error("method reference index is out of range");
    const auto& method = file.GetMethodId(index);
    const auto owner = file.GetMethodDeclaringClassDescriptorView(method);
    const auto name = file.GetMethodNameView(method);
    if (!class_descriptor(owner) || !bounded_name(name))
        return catalog_error("method owner or name exceeds the supported descriptor limits");

    MethodDescription result{{std::string(owner), std::string(name), "("}, 0};
    const auto& prototype = file.GetMethodPrototype(method);
    // Use AOSP's parameter accessor instead of reading prototype/type-list
    // offsets. Bound the assembled descriptor before appending each component.
    for (art::DexFileParameterIterator parameter(file, prototype);
         parameter.HasNext(); parameter.Next()) {
        const std::string_view descriptor = parameter.GetDescriptor();
        if (!bounded_name(descriptor) || descriptor == "V" ||
            descriptor.size() > max_descriptor_bytes - result.key.descriptor.size())
            return catalog_error("method parameter descriptor exceeds its limit");
        const std::uint32_t width = descriptor == "J" || descriptor == "D" ? 2 : 1;
        if (result.parameter_words > std::numeric_limits<std::uint16_t>::max() - width)
            return catalog_error("method parameter words exceed the DEX register limit");
        result.parameter_words += width;
        result.key.descriptor += descriptor;
    }
    const std::string_view return_type = file.GetReturnTypeDescriptor(prototype);
    if (!bounded_name(return_type) || result.key.descriptor.size() >= max_descriptor_bytes ||
        return_type.size() > max_descriptor_bytes - result.key.descriptor.size() - 1)
        return catalog_error("method return descriptor exceeds its limit");
    result.key.descriptor += ')';
    result.key.descriptor += return_type;
    return result;
}

[[nodiscard]] std::string image_source(const DexImage& image, const art::DexFile& file) noexcept {
    std::string result = image.source_path + "!/" + image.entry_name +
                         "#dex-sha1=" + file.GetSha1().ToString();
    if (file.HasDexContainer())
        result += ";container-offset=" + std::to_string(file.GetHeader().HeaderOffset());
    return result;
}

[[nodiscard]] DexCatalog::Result<std::vector<ReaderTryRegion>>
exception_regions(const art::DexFile& file, const art::CodeItemDataAccessor& code) noexcept {
    std::vector<ReaderTryRegion> regions;
    regions.reserve(code.TriesSize());
    std::size_t handler_count = 0;
    std::size_t descriptor_bytes = 0;
    for (const art::dex::TryItem& item : code.TryItems()) {
        ReaderTryRegion region{item.start_addr_, item.insn_count_, {}};
        for (art::CatchHandlerIterator handler(code, item); handler.HasNext(); handler.Next()) {
            if (++handler_count > max_exception_handlers)
                return catalog_error("exception-handler metadata exceeds its bounded limit");
            ReaderExceptionHandler target{handler.GetHandlerAddress(), std::nullopt};
            const auto type = handler.GetHandlerTypeIndex();
            if (type.IsValid()) {
                const auto descriptor = file.GetTypeDescriptorView(type);
                if (!class_descriptor(descriptor) ||
                    descriptor.size() > max_exception_descriptor_bytes - descriptor_bytes)
                    return catalog_error("exception-handler descriptors exceed their bounded limit");
                descriptor_bytes += descriptor.size();
                target.type_descriptor = std::string(descriptor);
            }
            region.handlers.push_back(std::move(target));
        }
        regions.push_back(std::move(region));
    }
    return regions;
}

}  // namespace

struct DexCatalog::Impl {
    struct Definition {
        std::uint32_t unit;
        std::uint16_t class_index;
    };

    struct Unit {
        std::unique_ptr<const art::DexFile> file;
        std::string source;
    };

    struct Image {
        std::string source_path;
        std::string entry_name;
        // Shared with the AOSP container, never a second retained byte copy.
        std::shared_ptr<const std::vector<std::uint8_t>> bytes;
        std::vector<std::pair<std::string, Definition>> definitions;
    };

    std::vector<Unit> units;
    std::vector<Image> images;
    std::unordered_map<std::string, Definition> definitions;
    std::unordered_set<std::string> loading;
    ClassLoader loader;
    std::size_t bytes = 0;

    [[nodiscard]] bool activate(const Image& image, std::string_view required_class) noexcept {
        bool found = required_class.empty();
        for (const auto& [owner, definition] : image.definitions) {
            if (required_class.empty() || owner == required_class) {
                definitions.emplace(owner, definition);
                found = true;
            }
        }
        return found;
    }
};

DexCatalog::DexCatalog() noexcept : impl_(std::make_unique<Impl>()) {}
DexCatalog::~DexCatalog() noexcept = default;

DexCatalog::Result<bool> DexCatalog::add_image(const DexImage& image,
                                             std::string_view required_class) noexcept {
    if (!required_class.empty() && !class_descriptor(required_class))
        return catalog_error("required class is not an L...; descriptor");
    if (image.bytes.size() < sizeof(art::DexFile::Header) || image.bytes.size() > max_image_bytes)
        return catalog_error("DEX image size is outside the standard-header to 64-MiB limit");

    for (const auto& retained : impl_->images) {
        if (retained.source_path != image.source_path || retained.entry_name != image.entry_name)
            continue;
        if (*retained.bytes != image.bytes)
            return catalog_error("DEX image content changed at " + image.source_path + "!/" + image.entry_name);
        return impl_->activate(retained, required_class);
    }

    auto bytes = std::make_shared<const std::vector<std::uint8_t>>(image.bytes);
    auto opened = aosp_dex::open_memory(bytes, image.source_path + "!/" + image.entry_name);
    if (!opened) return catalog_error(opened.error());
    if (opened->empty()) return catalog_error("verified image contains no standard DEX units");
    Impl::Image pending{image.source_path, image.entry_name, std::move(bytes), {}};
    std::vector<Impl::Unit> units;
    units.reserve(opened->size());
    bool contains = required_class.empty();
    for (auto& file : *opened) {
        if (file->NumClassDefs() > std::numeric_limits<std::uint16_t>::max())
            return catalog_error("class definition count exceeds the DEX type-index limit");
        const auto unit = static_cast<std::uint32_t>(impl_->units.size() + units.size());
        std::unordered_set<std::string> names;
        for (std::uint32_t index = 0; index < file->NumClassDefs(); ++index) {
            const auto class_index = static_cast<std::uint16_t>(index);
            const auto& definition = file->GetClassDef(class_index);
            const std::string_view descriptor = file->GetClassDescriptor(definition);
            if (!class_descriptor(descriptor) || !names.emplace(descriptor).second)
                return catalog_error("invalid or duplicate verified class definition");
            contains = contains || descriptor == required_class;
            pending.definitions.emplace_back(std::string(descriptor), Impl::Definition{unit, class_index});
        }
        std::string source = image_source(image, *file);
        units.push_back({std::move(file), std::move(source)});
    }
    if (!contains) return false;
    if (units.size() > max_units - impl_->units.size())
        return catalog_error("retained DEX unit count exceeds 1024");
    if (impl_->images.size() >= max_images)
        return catalog_error("retained DEX image count exceeds 32");
    if (image.bytes.size() > max_retained_bytes - impl_->bytes)
        return catalog_error("retained DEX bytes exceed 512 MiB");

    impl_->units.reserve(impl_->units.size() + units.size());
    impl_->images.reserve(impl_->images.size() + 1);
    for (auto& unit : units) impl_->units.push_back(std::move(unit));
    impl_->images.push_back(std::move(pending));
    impl_->bytes += image.bytes.size();
    return impl_->activate(impl_->images.back(), required_class);
}

void DexCatalog::set_class_loader(ClassLoader loader) noexcept { impl_->loader = std::move(loader); }

DexCatalog::Result<ReaderMethod> DexCatalog::find_method(const SnapshotMethod& key) noexcept {
    if (!class_descriptor(key.owner) || !bounded_name(key.name) || !bounded_name(key.descriptor))
        return catalog_error("invalid method lookup");
    auto definition = impl_->definitions.find(key.owner);
    if (definition == impl_->definitions.end() && impl_->loader) {
        if (!impl_->loading.insert(key.owner).second)
            return catalog_error("recursive class load for " + key.owner);
        struct LoadingGuard {
            std::unordered_set<std::string>& loading;
            const std::string& owner;
            ~LoadingGuard() noexcept { loading.erase(owner); }
        } guard{impl_->loading, key.owner};
        if (auto loaded = impl_->loader(key.owner); !loaded)
            return catalog_error("class loader failed for " + key.owner + ": " + loaded.error());
        definition = impl_->definitions.find(key.owner);
    }
    if (definition == impl_->definitions.end())
        return catalog_error("class definition unavailable: " + key.owner);

    const auto identity = definition->second;
    const auto& unit = impl_->units[identity.unit];
    const auto& file = *unit.file;
    const art::ClassAccessor cls(file, file.GetClassDef(identity.class_index));
    for (const auto& method : cls.GetMethods()) {
        if (file.GetMethodNameView(method.GetIndex()) != key.name) continue;
        auto description = describe_method(file, method.GetIndex());
        if (!description) return std::unexpected(description.error());
        if (description->key.owner != key.owner || description->key.descriptor != key.descriptor)
            continue;
        const auto code = method.GetInstructionsAndData();
        if (!code.HasCodeItem() || code.InsnsSizeInCodeUnits() == 0)
            return catalog_error("method has no readable bytecode: " + key.owner + "->" + key.name + key.descriptor);

        ReaderMethod reader;
        reader.key = std::move(description->key);
        reader.unit = identity.unit;
        reader.register_count = code.RegistersSize();
        reader.input_words = code.InsSize();
        reader.output_words = code.OutsSize();
        reader.is_static = (method.GetAccessFlags() & art::kAccStatic) != 0;
        if (reader.input_words > reader.register_count ||
            reader.input_words != description->parameter_words + (reader.is_static ? 0u : 1u))
            return catalog_error("method register/input metadata differs from its prototype");
        if (code.InsnsSizeInCodeUnits() > max_image_bytes / sizeof(std::uint16_t))
            return catalog_error("method code exceeds the image byte limit");
        const auto instructions = std::as_bytes(std::span(code.Insns(), code.InsnsSizeInCodeUnits()));
        reader.bytecode.resize(instructions.size());
        std::memcpy(reader.bytecode.data(), instructions.data(), instructions.size());
        auto regions = exception_regions(file, code);
        if (!regions) return std::unexpected(regions.error());
        reader.try_regions = std::move(*regions);
        reader.source = unit.source;
        return reader;
    }
    return catalog_error("exact declared method unavailable: " + key.owner + "->" + key.name + key.descriptor);
}

DexCatalog::Result<SnapshotMethod> DexCatalog::method_reference(std::uint32_t unit,
                                                              std::uint32_t index) const noexcept {
    if (unit >= impl_->units.size()) return catalog_error("method reference unit is out of range");
    auto result = describe_method(*impl_->units[unit].file, index);
    if (!result) return std::unexpected(result.error());
    return std::move(result->key);
}

DexCatalog::Result<SnapshotField> DexCatalog::field_reference(std::uint32_t unit,
                                                            std::uint32_t index) const noexcept {
    if (unit >= impl_->units.size() || index >= impl_->units[unit].file->NumFieldIds())
        return catalog_error("field reference index is out of range");
    const auto& file = *impl_->units[unit].file;
    const auto& field = file.GetFieldId(index);
    const auto owner = file.GetFieldDeclaringClassDescriptorView(field);
    const auto name = file.GetFieldNameView(field);
    const auto descriptor = file.GetFieldTypeDescriptorView(field);
    if (!class_descriptor(owner) || !bounded_name(name) || !bounded_name(descriptor))
        return catalog_error("field reference exceeds the supported descriptor limits");
    // A field-id reference has no declaration flags. The instruction decoder
    // supplies staticness from sget/sput versus iget/iput before JNI resolution.
    return SnapshotField{std::string(owner), std::string(name), std::string(descriptor), false};
}

DexCatalog::Result<std::string> DexCatalog::type_reference(std::uint32_t unit,
                                                         std::uint32_t index) const noexcept {
    if (unit >= impl_->units.size() || index >= impl_->units[unit].file->NumTypeIds())
        return catalog_error("type reference index is out of range");
    const auto descriptor = impl_->units[unit].file->GetTypeDescriptorView(
        art::dex::TypeIndex(static_cast<std::uint16_t>(index)));
    if (!bounded_name(descriptor)) return catalog_error("type descriptor exceeds its limit");
    return std::string(descriptor);
}

DexCatalog::Result<std::string> DexCatalog::string_reference(std::uint32_t unit,
                                                           std::uint32_t index) const noexcept {
    if (unit >= impl_->units.size() || index >= impl_->units[unit].file->NumStringIds())
        return catalog_error("string reference index is out of range");
    return std::string(impl_->units[unit].file->GetStringView(art::dex::StringIndex(index)));
}

std::size_t DexCatalog::retained_images() const noexcept { return impl_->images.size(); }
std::size_t DexCatalog::retained_units() const noexcept { return impl_->units.size(); }
std::size_t DexCatalog::retained_bytes() const noexcept { return impl_->bytes; }

}  // namespace backend::android17::os::detail
