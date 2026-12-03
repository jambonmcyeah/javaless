#include "backend/android17/os/parcel/codec_elf.hpp"

#include "backend/android17/os/parcel/codec_symbols.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <elf.h>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace backend::android17::os::detail {
namespace {

static_assert(std::endian::native == std::endian::little && sizeof(std::size_t) == 8);
inline constexpr std::uint64_t load_alignment = 16 * 1024;
inline constexpr std::uint64_t small_page_alignment = 4 * 1024;
inline constexpr std::uint64_t max_virtual_span = max_codec_image_bytes * 4;
inline constexpr std::size_t max_program_headers = 64;
inline constexpr std::size_t max_section_headers = 256;
inline constexpr std::size_t max_dynamic_entries = 128;
inline constexpr std::size_t max_dynamic_symbols = 4096;
inline constexpr std::size_t max_relocations = 8192;
inline constexpr std::size_t max_symbol_bytes = 1024;
inline constexpr std::size_t gnu_hash_header_words = 4;
inline constexpr std::uint32_t gnu_hash_initial = 5381;
inline constexpr std::uint32_t gnu_hash_multiplier = 33;
inline constexpr std::size_t bloom_word_bits = sizeof(Elf64_Addr) * 8;
inline constexpr std::size_t gnu_hash_bits = sizeof(std::uint32_t) * 8;
// ELF st_other reserves its low two bits for symbol visibility. Bionic's
// public ELF header supplies STV_* values but no ELF64_ST_VISIBILITY macro.
inline constexpr std::uint8_t symbol_visibility_mask = 0x03;

[[nodiscard]] bool contains(std::uint64_t begin, std::uint64_t length,
                            std::uint64_t position, std::uint64_t size) noexcept {
    return position >= begin && position - begin <= length && size <= length - (position - begin);
}

[[nodiscard]] std::uint32_t name_hash(std::string_view name) noexcept {
    std::uint32_t result = gnu_hash_initial;
    for (const unsigned char byte : name) result = result * gnu_hash_multiplier + byte;
    return result;
}

[[nodiscard]] std::unexpected<CodecModuleError> invalid(std::string message) noexcept {
    return std::unexpected(CodecModuleError{CodecModuleErrorCode::invalid_artifact(),
        "validate codec ELF", std::move(message)});
}

class ElfValidator final {
public:
    explicit ElfValidator(const CodecArtifact& artifact) noexcept
        : artifact_(artifact), bytes_(artifact.image), page_size_(::sysconf(_SC_PAGESIZE)) {}

    [[nodiscard]] std::expected<void, CodecModuleError> run() noexcept {
        auto result = read_headers();
        if (!result) return result;
        result = read_sections();
        if (!result) return result;
        result = read_dynamic();
        if (!result) return result;
        result = read_symbols();
        if (!result) return result;
        result = check_gnu_hash();
        if (!result) return result;
        return check_relocations();
    }

private:
    // All file records are copied from bounded byte spans. No input bytes are
    // reinterpreted as live C++ objects or as potentially unaligned ELF records.
    [[nodiscard]] bool copy(std::uint64_t offset, void* destination, std::size_t count) const noexcept {
        if (!contains(0, bytes_.size(), offset, count)) return false;
        std::memcpy(destination, bytes_.data() + static_cast<std::size_t>(offset), count);
        return true;
    }

    [[nodiscard]] const Elf64_Phdr* memory_segment(std::uint64_t address, std::uint64_t size,
        std::uint32_t required = PF_R, std::uint32_t forbidden = 0) const noexcept {
        for (const auto& segment : loads_) {
            if ((segment.p_flags & required) == required && !(segment.p_flags & forbidden) &&
                contains(segment.p_vaddr, segment.p_memsz, address, size)) return &segment;
        }
        return nullptr;
    }

    [[nodiscard]] std::optional<std::uint64_t> file_address(std::uint64_t address, std::uint64_t size,
        std::uint32_t required = PF_R, std::uint32_t forbidden = 0) const noexcept {
        const auto* segment = memory_segment(address, size, required, forbidden);
        if (!segment || !contains(segment->p_vaddr, segment->p_filesz, address, size)) return {};
        return segment->p_offset + address - segment->p_vaddr;
    }

    [[nodiscard]] bool readonly_section(const Elf64_Shdr& section) const noexcept {
        const auto offset = file_address(section.sh_addr, section.sh_size, PF_R, PF_W | PF_X);
        constexpr auto allowed_flags = SHF_ALLOC | SHF_INFO_LINK;
        return (section.sh_flags & SHF_ALLOC) && !(section.sh_flags & ~allowed_flags) &&
            offset && *offset == section.sh_offset;
    }

    [[nodiscard]] std::optional<std::uint64_t> tag(Elf64_Sxword name) const noexcept {
        for (const auto& item : dynamic_) if (item.d_tag == name) return item.d_un.d_val;
        return {};
    }

    [[nodiscard]] std::optional<std::string_view> string_at(std::uint64_t offset) const noexcept {
        if (!strings_ || offset >= strings_->sh_size) return {};
        const auto begin = strings_->sh_offset + offset;
        const auto available = static_cast<std::size_t>(strings_->sh_size - offset);
        const auto* text = reinterpret_cast<const char*>(bytes_.data() + static_cast<std::size_t>(begin));
        const auto* end = static_cast<const char*>(std::memchr(text, '\0', available));
        if (!end || static_cast<std::size_t>(end - text) > max_symbol_bytes) return {};
        return std::string_view(text, static_cast<std::size_t>(end - text));
    }

    [[nodiscard]] std::expected<void, CodecModuleError> read_headers() noexcept {
        if (page_size_ != small_page_alignment && page_size_ != load_alignment)
            return invalid("unsupported runtime page size for ELF protection");
        if (bytes_.size() > max_codec_image_bytes || !copy(0, &header_, sizeof(header_)))
            return invalid("truncated or oversized ELF header");
        if (std::memcmp(header_.e_ident, ELFMAG, SELFMAG) || header_.e_ident[EI_CLASS] != ELFCLASS64 ||
            header_.e_ident[EI_DATA] != ELFDATA2LSB || header_.e_ident[EI_VERSION] != EV_CURRENT ||
            header_.e_version != EV_CURRENT || header_.e_type != ET_DYN || header_.e_entry != 0 ||
            header_.e_machine != artifact_.elf_machine ||
            (header_.e_machine != EM_X86_64 && header_.e_machine != EM_AARCH64) ||
            header_.e_ehsize != sizeof(Elf64_Ehdr) || header_.e_flags != 0 ||
            header_.e_phentsize != sizeof(Elf64_Phdr) || header_.e_phnum == 0 ||
            header_.e_phnum > max_program_headers || header_.e_phoff < sizeof(Elf64_Ehdr) ||
            !contains(0, bytes_.size(), header_.e_phoff, std::uint64_t{header_.e_phnum} * sizeof(Elf64_Phdr)))
            return invalid("unsupported ELF identity or program-header layout");
        bool stack = false;
        for (std::uint32_t index = 0; index < header_.e_phnum; ++index) {
            Elf64_Phdr segment{};
            if (!copy(header_.e_phoff + index * sizeof(segment), &segment, sizeof(segment)))
                return invalid("program header exceeds the ELF image");
            if (segment.p_type == PT_NULL) continue;
            if (segment.p_vaddr > std::numeric_limits<std::uint64_t>::max() - segment.p_memsz ||
                !contains(0, bytes_.size(), segment.p_offset, segment.p_filesz))
                return invalid("program segment has an overflowing or truncated range");
            switch (segment.p_type) {
            case PT_LOAD:
                if (!(segment.p_flags & PF_R) || (segment.p_flags & ~(PF_R | PF_W | PF_X)) ||
                    (segment.p_flags & (PF_W | PF_X)) == (PF_W | PF_X) || segment.p_memsz == 0 ||
                    segment.p_filesz > segment.p_memsz || segment.p_memsz > max_codec_image_bytes ||
                    segment.p_vaddr > max_virtual_span || segment.p_memsz > max_virtual_span - segment.p_vaddr ||
                    segment.p_align < load_alignment || !std::has_single_bit(segment.p_align) ||
                    segment.p_offset % segment.p_align != segment.p_vaddr % segment.p_align)
                    return invalid("load segment violates bounds, W^X or 16-KiB alignment");
                for (const auto& previous : loads_) {
                    if (segment.p_vaddr < previous.p_vaddr + previous.p_memsz)
                        return invalid("load segments overlap or are not ordered");
                    const auto previous_page_end = (previous.p_vaddr + previous.p_memsz + load_alignment - 1) & ~(load_alignment - 1);
                    const auto this_page = segment.p_vaddr & ~(load_alignment - 1);
                    if (this_page < previous_page_end && segment.p_flags != previous.p_flags)
                        return invalid("load-page aliases have conflicting permissions");
                }
                loads_.push_back(segment);
                break;
            case PT_DYNAMIC:
                if (dynamic_segment_) return invalid("multiple dynamic segments");
                dynamic_segment_ = segment;
                break;
            case PT_GNU_RELRO:
                if (relro_) return invalid("multiple RELRO segments");
                relro_ = segment;
                break;
            case PT_GNU_STACK:
                if (stack || segment.p_flags != (PF_R | PF_W)) return invalid("missing or executable stack policy");
                stack = true;
                break;
            case PT_PHDR: case PT_NOTE: case PT_GNU_EH_FRAME: case PT_GNU_PROPERTY:
                break;
            default:
                return invalid("unsupported program segment, interpreter or TLS");
            }
        }
        if (!stack || !relro_ || !dynamic_segment_ || loads_.empty() ||
            loads_.back().p_vaddr + loads_.back().p_memsz - loads_.front().p_vaddr > max_virtual_span)
            return invalid("missing or inconsistent load/stack/RELRO metadata");
        // LLD 17 rounds RELRO through the final mapped page without extending
        // PT_LOAD's logical memory size. Newer LLD emits explicit NOBITS
        // padding. Both layouts protect the same bounded mapped bytes.
        const auto* relro_load = memory_segment(relro_->p_vaddr, relro_->p_filesz, PF_R | PF_W, PF_X);
        const auto relro_file = file_address(relro_->p_vaddr, relro_->p_filesz, PF_R | PF_W, PF_X);
        const auto page_size = static_cast<std::uint64_t>(page_size_);
        if (!relro_load || !relro_file || *relro_file != relro_->p_offset || relro_->p_filesz == 0 ||
            relro_->p_memsz < relro_->p_filesz || relro_->p_flags != PF_R ||
            (relro_->p_vaddr + relro_->p_memsz) % page_size != 0 ||
            relro_->p_vaddr + relro_->p_memsz >
                ((relro_load->p_vaddr + relro_load->p_memsz + page_size - 1) & ~(page_size - 1)))
            return invalid("RELRO range exceeds mapped pages or leaves a partial unprotected tail");
        const auto dynamic_file = file_address(dynamic_segment_->p_vaddr, dynamic_segment_->p_filesz, PF_R | PF_W, PF_X);
        if (!dynamic_file || *dynamic_file != dynamic_segment_->p_offset ||
            dynamic_segment_->p_filesz != dynamic_segment_->p_memsz ||
            dynamic_segment_->p_filesz == 0 || dynamic_segment_->p_filesz % sizeof(Elf64_Dyn) != 0 ||
            dynamic_segment_->p_filesz / sizeof(Elf64_Dyn) > max_dynamic_entries ||
            !contains(relro_->p_vaddr, relro_->p_memsz, dynamic_segment_->p_vaddr, dynamic_segment_->p_memsz))
            return invalid("dynamic segment is not a bounded RELRO-backed table");
        for (std::uint32_t index = 0; index < header_.e_phnum; ++index) {
            Elf64_Phdr segment{};
            if (!copy(header_.e_phoff + index * sizeof(segment), &segment, sizeof(segment)))
                return invalid("truncated program header");
            if (segment.p_type != PT_PHDR && segment.p_type != PT_NOTE &&
                segment.p_type != PT_GNU_EH_FRAME && segment.p_type != PT_GNU_PROPERTY) continue;
            const auto file = file_address(segment.p_vaddr, segment.p_filesz, PF_R, PF_W | PF_X);
            if (!file || *file != segment.p_offset || segment.p_filesz != segment.p_memsz ||
                segment.p_flags != PF_R)
                return invalid("auxiliary program header is not a bounded read-only mapping");
            if (segment.p_type == PT_PHDR && (segment.p_offset != header_.e_phoff ||
                segment.p_filesz != std::uint64_t{header_.e_phnum} * sizeof(Elf64_Phdr)))
                return invalid("PHDR segment does not describe the program-header table");
        }
        return {};
    }

    [[nodiscard]] std::expected<void, CodecModuleError> read_sections() noexcept {
        if (header_.e_shentsize != sizeof(Elf64_Shdr) || header_.e_shnum == 0 ||
            header_.e_shnum > max_section_headers || header_.e_shstrndx >= header_.e_shnum ||
            !contains(0, bytes_.size(), header_.e_shoff, std::uint64_t{header_.e_shnum} * sizeof(Elf64_Shdr)))
            return invalid("unsupported section-header layout");
        sections_.resize(header_.e_shnum);
        for (std::uint32_t index = 0; index < header_.e_shnum; ++index) {
            auto& section = sections_[index];
            if (!copy(header_.e_shoff + index * sizeof(section), &section, sizeof(section)))
                return invalid("section header exceeds the image");
            if (index == 0) {
                const Elf64_Shdr empty{};
                if (std::memcmp(&section, &empty, sizeof(empty)) != 0) return invalid("ELF null section is not empty");
                continue;
            }
            if ((section.sh_flags & SHF_TLS) || section.sh_type == SHT_INIT_ARRAY ||
                section.sh_type == SHT_FINI_ARRAY || section.sh_type == SHT_PREINIT_ARRAY ||
                section.sh_type == SHT_REL)
                return invalid("TLS, constructors or implicit-addend relocations are forbidden");
            if (section.sh_addralign && !std::has_single_bit(section.sh_addralign))
                return invalid("section alignment is not a power of two");
            if (section.sh_type != SHT_NOBITS && !contains(0, bytes_.size(), section.sh_offset, section.sh_size))
                return invalid("section file range exceeds the image");
            if (section.sh_flags & SHF_ALLOC) {
                const auto* load = memory_segment(section.sh_addr, section.sh_size);
                const auto file = section.sh_type == SHT_NOBITS ? std::optional<std::uint64_t>{section.sh_offset} :
                    file_address(section.sh_addr, section.sh_size);
                if (!load || !file || *file != section.sh_offset ||
                    ((section.sh_flags & SHF_WRITE) && !(load->p_flags & PF_W)) ||
                    ((section.sh_flags & SHF_EXECINSTR) && !(load->p_flags & PF_X)))
                    return invalid("allocated section disagrees with its load segment");
                for (std::uint32_t previous = 1; previous < index && section.sh_size; ++previous) {
                    const auto& other = sections_[previous];
                    if ((other.sh_flags & SHF_ALLOC) && other.sh_size &&
                        section.sh_addr < other.sh_addr + other.sh_size &&
                        other.sh_addr < section.sh_addr + section.sh_size)
                        return invalid("allocated sections have overlapping memory ranges");
                }
            }
            switch (section.sh_type) {
            case SHT_DYNAMIC:
                if (dynamic_section_) return invalid("multiple dynamic sections");
                dynamic_section_ = index;
                break;
            case SHT_DYNSYM:
                if (symbol_section_) return invalid("multiple dynamic symbol tables");
                symbol_section_ = index;
                break;
            case SHT_GNU_HASH:
                if (hash_section_) return invalid("multiple GNU hash tables");
                hash_section_ = index;
                break;
            default: break;
            }
        }
        if (!dynamic_section_ || !symbol_section_ || !hash_section_)
            return invalid("missing dynamic, symbol or GNU hash section");
        const auto& dynamic = sections_[*dynamic_section_];
        const auto& symbols = sections_[*symbol_section_];
        if (dynamic.sh_offset != dynamic_segment_->p_offset || dynamic.sh_addr != dynamic_segment_->p_vaddr ||
            dynamic.sh_size != dynamic_segment_->p_filesz || dynamic.sh_entsize != sizeof(Elf64_Dyn) ||
            dynamic.sh_link >= sections_.size() || dynamic.sh_link == 0 || symbols.sh_link != dynamic.sh_link ||
            symbols.sh_entsize != sizeof(Elf64_Sym) || symbols.sh_size % sizeof(Elf64_Sym) != 0 ||
            symbols.sh_addr % alignof(Elf64_Sym) != 0 || dynamic.sh_addr % alignof(Elf64_Dyn) != 0 ||
            symbols.sh_size == 0 || symbols.sh_size / sizeof(Elf64_Sym) > max_dynamic_symbols ||
            !readonly_section(symbols))
            return invalid("dynamic sections disagree with their program headers or linked tables");
        strings_ = &sections_[dynamic.sh_link];
        if (strings_->sh_type != SHT_STRTAB || strings_->sh_size == 0 || !readonly_section(*strings_) ||
            bytes_[strings_->sh_offset] != 0 || bytes_[strings_->sh_offset + strings_->sh_size - 1] != 0)
            return invalid("dynamic strings are not a bounded read-only string table");
        const auto& hash = sections_[*hash_section_];
        if (!readonly_section(hash) || hash.sh_link != *symbol_section_ || hash.sh_addr % alignof(Elf64_Addr) != 0)
            return invalid("GNU hash table disagrees with dynamic symbols");
        return {};
    }

    [[nodiscard]] std::expected<void, CodecModuleError> read_dynamic() noexcept {
        bool terminated = false;
        for (std::uint64_t offset = 0; offset < dynamic_segment_->p_filesz; offset += sizeof(Elf64_Dyn)) {
            Elf64_Dyn item{};
            if (!copy(dynamic_segment_->p_offset + offset, &item, sizeof(item))) return invalid("truncated dynamic entry");
            if (item.d_tag == DT_NULL) { terminated = true; continue; }
            if (terminated) return invalid("non-null dynamic entry follows the terminator");
            if (tag(item.d_tag)) return invalid("duplicate dynamic tag");
            switch (item.d_tag) {
            case DT_GNU_HASH: case DT_STRTAB: case DT_STRSZ: case DT_SYMTAB: case DT_SYMENT:
            case DT_SONAME: case DT_RELA: case DT_RELASZ: case DT_RELAENT: case DT_RELACOUNT:
            case DT_JMPREL: case DT_PLTRELSZ: case DT_PLTREL: case DT_PLTGOT:
            case DT_FLAGS: case DT_FLAGS_1: case DT_BIND_NOW:
                break;
            default:
                return invalid("unsupported dynamic tag, dependency, initialization or search path");
            }
            dynamic_.push_back(item);
        }
        if (!terminated || tag(DT_STRTAB) != strings_->sh_addr || tag(DT_STRSZ) != strings_->sh_size ||
            tag(DT_SYMTAB) != sections_[*symbol_section_].sh_addr || tag(DT_SYMENT) != sizeof(Elf64_Sym) ||
            tag(DT_GNU_HASH) != sections_[*hash_section_].sh_addr || !tag(DT_SONAME))
            return invalid("dynamic addresses disagree with bounded section tables");
        const auto soname = string_at(*tag(DT_SONAME));
        if (!soname || *soname != artifact_.module_name) return invalid("ELF SONAME differs from the artifact");
        const auto flags = tag(DT_FLAGS).value_or(0);
        const auto flags1 = tag(DT_FLAGS_1).value_or(0);
        if ((flags & ~std::uint64_t{DF_BIND_NOW}) || (flags1 & ~std::uint64_t{DF_1_NOW}) ||
            (!tag(DT_BIND_NOW) && !(flags & DF_BIND_NOW) && !(flags1 & DF_1_NOW)))
            return invalid("dynamic flags require unsupported behavior or lazy binding");
        if (const auto got = tag(DT_PLTGOT); got &&
            (!memory_segment(*got, sizeof(Elf64_Addr), PF_R | PF_W, PF_X) ||
             !contains(relro_->p_vaddr, relro_->p_memsz, *got, sizeof(Elf64_Addr))))
            return invalid("PLT/GOT lies outside bounded RELRO storage");
        return {};
    }

    [[nodiscard]] std::expected<void, CodecModuleError> read_symbols() noexcept {
        if (artifact_.operations.empty() || artifact_.operations.size() > max_codec_operations ||
            artifact_.schema_id.size() != sizeof(javaless_codec_identity::schema_id))
            return invalid("invalid expected operation set or schema identity");
        const auto& section = sections_[*symbol_section_];
        symbols_.resize(section.sh_size / sizeof(Elf64_Sym));
        symbol_names_.resize(symbols_.size());
        std::vector<bool> found(artifact_.operations.size());
        bool identity_found = false;
        for (std::size_t index = 0; index < symbols_.size(); ++index) {
            auto& symbol = symbols_[index];
            if (!copy(section.sh_offset + index * sizeof(symbol), &symbol, sizeof(symbol))) return invalid("truncated dynamic symbol");
            if (index == 0) {
                const Elf64_Sym empty{};
                if (std::memcmp(&symbol, &empty, sizeof(empty)) != 0) return invalid("dynamic null symbol is not empty");
                continue;
            }
            const auto name = string_at(symbol.st_name);
            if (!name || name->empty() ||
                std::find(symbol_names_.begin(), symbol_names_.begin() + index, *name) != symbol_names_.begin() + index)
                return invalid("invalid or duplicate dynamic symbol name");
            symbol_names_[index] = *name;
            const auto binding = ELF64_ST_BIND(symbol.st_info);
            const auto type = ELF64_ST_TYPE(symbol.st_info);
            const auto visibility = symbol.st_other & symbol_visibility_mask;
            if (binding != STB_GLOBAL || (symbol.st_other & ~std::uint8_t{3}) ||
                (visibility != STV_DEFAULT && visibility != STV_PROTECTED))
                return invalid("dynamic symbol has unsupported binding or visibility");
            if (symbol.st_shndx == SHN_UNDEF) {
                if ((type != STT_NOTYPE && type != STT_FUNC) || symbol.st_value != 0 || symbol.st_size != 0 ||
                    visibility != STV_DEFAULT || std::ranges::find(codec_bridge_symbols, *name) == codec_bridge_symbols.end())
                    return invalid("ELF imports an unexpected symbol or nonfunction bridge binding");
                continue;
            }
            if (symbol.st_shndx >= sections_.size() || symbol.st_shndx == 0 || symbol.st_size == 0 ||
                !(sections_[symbol.st_shndx].sh_flags & SHF_ALLOC) ||
                !contains(sections_[symbol.st_shndx].sh_addr, sections_[symbol.st_shndx].sh_size, symbol.st_value, symbol.st_size))
                return invalid("defined symbol has an invalid section or range");
            if (*name == codec_identity_symbol) {
                const auto position = file_address(symbol.st_value, symbol.st_size, PF_R, PF_W | PF_X);
                javaless_codec_identity identity{};
                if (identity_found || type != STT_OBJECT || symbol.st_size != codec_identity_size ||
                    !position || !copy(*position, &identity, sizeof(identity)))
                    return invalid("codec identity is not one bounded read-only object");
                if (identity.abi_version != artifact_.abi_version || identity.record_size != sizeof(identity) ||
                    std::memcmp(identity.schema_id, artifact_.schema_id.data(), sizeof(identity.schema_id)) != 0)
                    return invalid("read-only ELF identity differs from the expected schema or ABI");
                identity_found = true;
                continue;
            }
            const auto expected = std::ranges::find(artifact_.operations, *name);
            if (expected == artifact_.operations.end() || type != STT_FUNC ||
                !file_address(symbol.st_value, symbol.st_size, PF_R | PF_X, PF_W))
                return invalid("ELF exports an unexpected, non-executable or IFUNC operation");
            const auto ordinal = static_cast<std::size_t>(expected - artifact_.operations.begin());
            if (found[ordinal]) return invalid("duplicate operation definition");
            found[ordinal] = true;
        }
        if (!identity_found || !std::ranges::all_of(found, [](bool value) noexcept { return value; }))
            return invalid("ELF does not define the complete expected operation set and identity");
        return {};
    }

    [[nodiscard]] std::expected<void, CodecModuleError> check_gnu_hash() const noexcept {
        const auto& section = sections_[*hash_section_];
        std::array<std::uint32_t, gnu_hash_header_words> header{};
        if (section.sh_size < sizeof(header) || !copy(section.sh_offset, header.data(), sizeof(header)))
            return invalid("truncated GNU hash header");
        const auto buckets = header[0], first_symbol = header[1], bloom_words = header[2], bloom_shift = header[3];
        if (buckets == 0 || buckets > max_dynamic_symbols || first_symbol == 0 || first_symbol > symbols_.size() ||
            bloom_words == 0 || bloom_words > max_dynamic_symbols || !std::has_single_bit(bloom_words) ||
            bloom_shift >= gnu_hash_bits)
            return invalid("invalid GNU hash bounds or bloom parameters");
        const auto bloom_offset = section.sh_offset + sizeof(header);
        const auto bucket_offset = bloom_offset + std::uint64_t{bloom_words} * sizeof(Elf64_Addr);
        const auto chain_offset = bucket_offset + std::uint64_t{buckets} * sizeof(std::uint32_t);
        if (section.sh_size != sizeof(header) + std::uint64_t{bloom_words} * sizeof(Elf64_Addr) +
                std::uint64_t{buckets} * sizeof(std::uint32_t) + (symbols_.size() - first_symbol) * sizeof(std::uint32_t))
            return invalid("GNU hash arrays disagree with the dynamic symbol count");
        std::vector<bool> covered(symbols_.size());
        for (std::size_t index = 1; index < first_symbol; ++index) {
            if (symbols_[index].st_shndx != SHN_UNDEF) return invalid("export is omitted from the GNU hash index");
        }
        for (std::uint32_t bucket = 0; bucket < buckets; ++bucket) {
            std::uint32_t first = 0;
            if (!copy(bucket_offset + bucket * sizeof(first), &first, sizeof(first))) return invalid("truncated GNU hash bucket");
            if (first == 0) continue;
            if (first < first_symbol || first >= symbols_.size()) return invalid("GNU hash bucket points outside the symbol table");
            bool terminated = false;
            for (std::size_t index = first; index < symbols_.size(); ++index) {
                if (covered[index] || symbols_[index].st_shndx == SHN_UNDEF) return invalid("GNU hash chain overlaps or references an import");
                covered[index] = true;
                std::uint32_t chain = 0;
                if (!copy(chain_offset + (index - first_symbol) * sizeof(chain), &chain, sizeof(chain)))
                    return invalid("truncated GNU hash chain");
                const auto hash = name_hash(symbol_names_[index]);
                if (hash % buckets != bucket || (chain & ~1u) != (hash & ~1u))
                    return invalid("GNU hash chain disagrees with its symbol name");
                Elf64_Addr bloom = 0;
                const auto word = (hash / bloom_word_bits) & (bloom_words - 1);
                if (!copy(bloom_offset + word * sizeof(bloom), &bloom, sizeof(bloom))) return invalid("truncated GNU hash bloom filter");
                const auto required = (UINT64_C(1) << (hash % bloom_word_bits)) |
                    (UINT64_C(1) << ((hash >> bloom_shift) % bloom_word_bits));
                if ((bloom & required) != required) return invalid("GNU hash bloom filter cannot find its exported symbol");
                if (chain & 1u) { terminated = true; break; }
            }
            if (!terminated) return invalid("unterminated GNU hash chain");
        }
        for (std::size_t index = first_symbol; index < symbols_.size(); ++index)
            if (!covered[index]) return invalid("dynamic export is unreachable through GNU hash");
        return {};
    }

    [[nodiscard]] std::expected<void, CodecModuleError> relocation_table(
        Elf64_Sxword address_tag, Elf64_Sxword size_tag, bool plt,
        std::vector<std::uint64_t>& targets) const noexcept {
        const auto address = tag(address_tag), size = tag(size_tag);
        if (!address && !size) return {};
        if (!address || !size || *size == 0 || *size % sizeof(Elf64_Rela) != 0 ||
            *size / sizeof(Elf64_Rela) > max_relocations)
            return invalid("invalid relocation address/size pair");
        if ((plt && tag(DT_PLTREL) != DT_RELA) || (!plt && tag(DT_RELAENT) != sizeof(Elf64_Rela)))
            return invalid("unsupported relocation entry format");
        const auto file = file_address(*address, *size, PF_R, PF_W | PF_X);
        const auto section = std::ranges::find_if(sections_, [&](const auto& candidate) noexcept {
            return candidate.sh_type == SHT_RELA && candidate.sh_addr == *address && candidate.sh_size == *size &&
                candidate.sh_link == *symbol_section_ && candidate.sh_entsize == sizeof(Elf64_Rela);
        });
        if (!file || section == sections_.end() || section->sh_offset != *file ||
            !readonly_section(*section) || *address % alignof(Elf64_Rela) != 0)
            return invalid("relocation table disagrees with its read-only section");
        const auto relative_type = header_.e_machine == EM_X86_64 ? R_X86_64_RELATIVE : R_AARCH64_RELATIVE;
        const auto global_type = header_.e_machine == EM_X86_64 ? R_X86_64_GLOB_DAT : R_AARCH64_GLOB_DAT;
        const auto jump_type = header_.e_machine == EM_X86_64 ? R_X86_64_JUMP_SLOT : R_AARCH64_JUMP_SLOT;
        const auto relative_count = plt ? 0 : tag(DT_RELACOUNT).value_or(0);
        if (relative_count > *size / sizeof(Elf64_Rela)) return invalid("relative relocation prefix exceeds its table");
        for (std::uint64_t offset = 0; offset < *size; offset += sizeof(Elf64_Rela)) {
            Elf64_Rela relocation{};
            if (!copy(*file + offset, &relocation, sizeof(relocation))) return invalid("truncated relocation entry");
            const auto type = ELF64_R_TYPE(relocation.r_info), symbol = ELF64_R_SYM(relocation.r_info);
            const auto storage = std::ranges::find_if(sections_, [&](const auto& candidate) noexcept {
                return candidate.sh_type == SHT_PROGBITS &&
                    candidate.sh_flags == (SHF_ALLOC | SHF_WRITE) &&
                    contains(candidate.sh_addr, candidate.sh_size, relocation.r_offset, sizeof(Elf64_Addr));
            });
            if (relocation.r_offset % alignof(Elf64_Addr) != 0 ||
                !memory_segment(relocation.r_offset, sizeof(Elf64_Addr), PF_R | PF_W, PF_X) ||
                !contains(relro_->p_vaddr, relro_->p_memsz, relocation.r_offset, sizeof(Elf64_Addr)) ||
                storage == sections_.end() ||
                std::ranges::find(targets, relocation.r_offset) != targets.end())
                return invalid("relocation target is repeated or outside writable RELRO storage");
            targets.push_back(relocation.r_offset);
            if (offset / sizeof(Elf64_Rela) < relative_count && type != static_cast<std::uint32_t>(relative_type))
                return invalid("relative relocation prefix contains another relocation type");
            if (type == static_cast<std::uint32_t>(relative_type) && !plt) {
                if (symbol != 0 || relocation.r_addend < 0 ||
                    !memory_segment(static_cast<std::uint64_t>(relocation.r_addend), 1))
                    return invalid("relative relocation has an invalid symbol or image address");
            } else if (type == static_cast<std::uint32_t>(plt ? jump_type : global_type)) {
                if (symbol == 0 || symbol >= symbols_.size() || relocation.r_addend != 0 ||
                    (plt && ELF64_ST_TYPE(symbols_[symbol].st_info) == STT_OBJECT))
                    return invalid("symbol relocation has an invalid index, addend or callable target");
            } else {
                return invalid("unsupported relocation type, including IFUNC/IRELATIVE or TLS resolution");
            }
        }
        return {};
    }

    [[nodiscard]] std::expected<void, CodecModuleError> check_relocations() const noexcept {
        if ((!tag(DT_RELA) && (tag(DT_RELAENT) || tag(DT_RELACOUNT))) ||
            (!tag(DT_JMPREL) && tag(DT_PLTREL))) return invalid("orphan relocation metadata");
        std::vector<std::uint64_t> targets;
        auto result = relocation_table(DT_RELA, DT_RELASZ, false, targets);
        if (!result) return result;
        result = relocation_table(DT_JMPREL, DT_PLTRELSZ, true, targets);
        if (!result) return result;
        for (const auto& section : sections_) {
            if (section.sh_type != SHT_RELA || !(section.sh_flags & SHF_ALLOC)) continue;
            const bool regular = tag(DT_RELA) == section.sh_addr && tag(DT_RELASZ) == section.sh_size;
            const bool plt = tag(DT_JMPREL) == section.sh_addr && tag(DT_PLTRELSZ) == section.sh_size;
            if (!regular && !plt) return invalid("allocated relocation section is not declared by the dynamic loader table");
        }
        return {};
    }

    const CodecArtifact& artifact_;
    std::span<const std::uint8_t> bytes_;
    long page_size_;
    Elf64_Ehdr header_{};
    std::vector<Elf64_Phdr> loads_;
    std::optional<Elf64_Phdr> dynamic_segment_;
    std::optional<Elf64_Phdr> relro_;
    std::vector<Elf64_Shdr> sections_;
    std::optional<std::uint32_t> dynamic_section_;
    std::optional<std::uint32_t> symbol_section_;
    std::optional<std::uint32_t> hash_section_;
    const Elf64_Shdr* strings_ = nullptr;
    std::vector<Elf64_Dyn> dynamic_;
    std::vector<Elf64_Sym> symbols_;
    std::vector<std::string_view> symbol_names_;
};

} // namespace

std::expected<void, CodecModuleError> validate_codec_elf(const CodecArtifact& artifact) noexcept {
    return ElfValidator{artifact}.run();
}

} // namespace backend::android17::os::detail
