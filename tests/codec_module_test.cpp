#include <sdk/os/codec_artifact.hpp>
#include <sdk/os/codec_module.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <elf.h>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <limits>
#include <linux/memfd.h>
#include <span>
#include <string>
#include <string_view>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {
namespace codec = backend::contracts::os::CodecModule;
using Native = backend::DefaultBackend::ModuleLoader;
constexpr std::string_view schema = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
constexpr std::string_view first_symbol = "codec_v1_fixture_first";
constexpr std::string_view second_symbol = "codec_v1_fixture_second";
constexpr int immutable_seals = F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;
constexpr std::int32_t bridge_value = 42;
constexpr std::int32_t second_value = 91;
int checks = 0;
int failures = 0;
int bridge_calls = 0;

void check(bool condition, std::string_view message) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %.*s\n", static_cast<int>(message.size()), message.data());
    }
}

[[nodiscard]] codec::Artifact artifact(const char* path) noexcept {
    codec::Artifact result;
    result.elf_machine = EM_X86_64;
    result.schema_id = schema;
    result.module_name = "libcodec_fixture.so";
    result.operations = {std::string(first_symbol), std::string(second_symbol)};
    std::ifstream input(path, std::ios::binary);
    result.image.assign(std::istreambuf_iterator<char>(input), {});
    return result;
}

template<class T>
[[nodiscard]] T read(const codec::Artifact& value, std::size_t offset) noexcept {
    T result{};
    if (offset <= value.image.size() && sizeof(T) <= value.image.size() - offset)
        std::memcpy(&result, value.image.data() + offset, sizeof(T));
    else check(false, "test fixture record is in bounds");
    return result;
}

template<class T>
void write(codec::Artifact& value, std::size_t offset, const T& record) noexcept {
    if (offset <= value.image.size() && sizeof(T) <= value.image.size() - offset)
        std::memcpy(value.image.data() + offset, &record, sizeof(record));
    else check(false, "test fixture mutation is in bounds");
}

[[nodiscard]] std::size_t program_offset(const codec::Artifact& value, std::uint32_t type,
                                          std::uint32_t flags = 0) noexcept {
    const auto header = read<Elf64_Ehdr>(value, 0);
    for (std::uint32_t index = 0; index < header.e_phnum; ++index) {
        const auto offset = header.e_phoff + index * sizeof(Elf64_Phdr);
        const auto item = read<Elf64_Phdr>(value, offset);
        if (item.p_type == type && (!flags || item.p_flags == flags)) return offset;
    }
    check(false, "fixture has requested program header");
    return 0;
}

[[nodiscard]] std::size_t section_offset(const codec::Artifact& value, std::uint32_t type) noexcept {
    const auto header = read<Elf64_Ehdr>(value, 0);
    for (std::uint32_t index = 0; index < header.e_shnum; ++index) {
        const auto offset = header.e_shoff + index * sizeof(Elf64_Shdr);
        if (read<Elf64_Shdr>(value, offset).sh_type == type) return offset;
    }
    check(false, "fixture has requested section");
    return 0;
}

[[nodiscard]] std::size_t dynamic_offset(const codec::Artifact& value, Elf64_Sxword tag) noexcept {
    const auto segment = read<Elf64_Phdr>(value, program_offset(value, PT_DYNAMIC));
    for (std::uint64_t index = 0; index < segment.p_filesz; index += sizeof(Elf64_Dyn)) {
        const auto offset = segment.p_offset + index;
        if (read<Elf64_Dyn>(value, offset).d_tag == tag) return offset;
    }
    check(false, "fixture has requested dynamic entry");
    return 0;
}

[[nodiscard]] std::size_t symbol_offset(const codec::Artifact& value, std::string_view name) noexcept {
    const auto header = read<Elf64_Ehdr>(value, 0);
    const auto symbols = read<Elf64_Shdr>(value, section_offset(value, SHT_DYNSYM));
    const auto strings = read<Elf64_Shdr>(value, header.e_shoff + symbols.sh_link * sizeof(Elf64_Shdr));
    for (std::uint64_t index = 0; index < symbols.sh_size; index += sizeof(Elf64_Sym)) {
        const auto offset = symbols.sh_offset + index;
        const auto item = read<Elf64_Sym>(value, offset);
        const auto begin = strings.sh_offset + item.st_name;
        if (begin < value.image.size() && name.size() < value.image.size() - begin &&
            value.image[begin + name.size()] == 0 &&
            std::memcmp(value.image.data() + begin, name.data(), name.size()) == 0) return offset;
    }
    check(false, "fixture has requested dynamic symbol");
    return 0;
}

void reject(const codec::Artifact& value, std::string_view message) noexcept {
    auto result = sdk::os::detail::validate_codec_artifact(value, static_cast<std::size_t>(::sysconf(_SC_PAGESIZE)));
    check(!result && result.error().code == codec::Artifact::Code::invalid_artifact(), message);
    auto loaded = sdk::os::CodecModule<>::load(value, -1, schema);
    check(!loaded && loaded.error().index() == 0 && std::get<0>(loaded.error()).code == codec::Artifact::Code::invalid_artifact(),
          "malformed ELF is rejected before touching a descriptor or the platform loader");
}

[[nodiscard]] int raw_file(std::span<const std::uint8_t> image, int seals) noexcept {
    const int descriptor = static_cast<int>(::syscall(SYS_memfd_create, "codec-test", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (descriptor < 0) return -1;
    std::size_t offset = 0;
    while (offset < image.size()) {
        const auto count = ::write(descriptor, image.data() + offset, image.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { (void)::close(descriptor); return -1; }
        offset += static_cast<std::size_t>(count);
    }
    if (seals && ::fcntl(descriptor, F_ADD_SEALS, seals) < 0) { (void)::close(descriptor); return -1; }
    return descriptor;
}

void malformed(const codec::Artifact& healthy) noexcept {
    {
        auto value = healthy; value.image.resize(sizeof(Elf64_Ehdr) - 1);
        reject(value, "truncated ELF header rejected");
    }
    for (const bool program : {false, true}) {
        auto value = healthy; auto header = read<Elf64_Ehdr>(value, 0);
        if (program) header.e_phoff = std::numeric_limits<std::uint64_t>::max();
        else header.e_shoff = std::numeric_limits<std::uint64_t>::max();
        write(value, 0, header); reject(value, "overflowing header table offset rejected");
    }
    {
        auto value = healthy; auto header = read<Elf64_Ehdr>(value, 0); header.e_machine = EM_386;
        write(value, 0, header); reject(value, "wrong ELF architecture rejected");
    }
    for (const auto flags : {PF_R | PF_W | PF_X, PF_R | PF_X}) {
        auto value = healthy;
        const auto offset = program_offset(value, flags == (PF_R | PF_X) ? PT_GNU_STACK : PT_LOAD, PF_R | PF_W);
        auto segment = read<Elf64_Phdr>(value, offset); segment.p_flags = flags;
        write(value, offset, segment); reject(value, "writable code or executable stack rejected");
    }
    for (const auto type : {PT_TLS, PT_INTERP, PT_NULL}) {
        auto value = healthy; const auto offset = program_offset(value, PT_GNU_RELRO);
        auto segment = read<Elf64_Phdr>(value, offset); segment.p_type = type;
        write(value, offset, segment); reject(value, "TLS, interpreter and missing RELRO rejected");
    }
    {
        auto value = healthy; const auto offset = program_offset(value, PT_LOAD, PF_R | PF_X);
        auto segment = read<Elf64_Phdr>(value, offset); segment.p_align = 4096;
        write(value, offset, segment); reject(value, "insufficient load alignment rejected");
    }
    {
        auto value = healthy; const auto offset = program_offset(value, PT_LOAD, PF_R | PF_X);
        auto segment = read<Elf64_Phdr>(value, offset); segment.p_vaddr = std::numeric_limits<std::uint64_t>::max();
        write(value, offset, segment); reject(value, "overflowing virtual range rejected");
    }
    for (const auto tag : {DT_NEEDED, DT_RPATH, DT_RUNPATH, DT_INIT, DT_FINI, DT_PREINIT_ARRAY}) {
        auto value = healthy; const auto offset = dynamic_offset(value, DT_FLAGS);
        auto item = read<Elf64_Dyn>(value, offset); item.d_tag = tag;
        write(value, offset, item); reject(value, "dependencies, search paths and initialization tags rejected");
    }
    {
        auto value = healthy; const auto offset = dynamic_offset(value, DT_SYMTAB);
        auto item = read<Elf64_Dyn>(value, offset); item.d_un.d_ptr += sizeof(Elf64_Sym);
        write(value, offset, item); reject(value, "dynamic symbol pointer must agree with the bounded section");
    }
    {
        auto value = healthy; const auto offset = section_offset(value, SHT_DYNSYM);
        auto item = read<Elf64_Shdr>(value, offset); item.sh_size = std::numeric_limits<std::uint64_t>::max();
        write(value, offset, item); reject(value, "overflowing section range rejected");
    }
    {
        auto value = healthy; const auto offset = section_offset(value, SHT_DYNSYM);
        auto item = read<Elf64_Shdr>(value, offset); item.sh_flags |= SHF_TLS;
        write(value, offset, item); reject(value, "TLS section rejected");
    }
    {
        auto value = healthy; const auto offset = symbol_offset(value, "codec_v1_read_i32");
        const auto symbol = read<Elf64_Sym>(value, offset);
        const auto header = read<Elf64_Ehdr>(value, 0);
        const auto table = read<Elf64_Shdr>(value, section_offset(value, SHT_DYNSYM));
        const auto strings = read<Elf64_Shdr>(value, header.e_shoff + table.sh_link * sizeof(Elf64_Shdr));
        value.image[strings.sh_offset + symbol.st_name] = 'x';
        reject(value, "unexpected imported bridge symbol rejected");
    }
    for (const auto type : {STT_GNU_IFUNC, STT_OBJECT}) {
        auto value = healthy; const auto offset = symbol_offset(value, first_symbol);
        auto symbol = read<Elf64_Sym>(value, offset); symbol.st_info = ELF64_ST_INFO(STB_GLOBAL, type);
        write(value, offset, symbol); reject(value, "IFUNC or data entrypoint rejected before resolution");
    }
    {
        auto value = healthy; const auto offset = symbol_offset(value, first_symbol);
        auto symbol = read<Elf64_Sym>(value, offset); symbol.st_size = std::numeric_limits<std::uint64_t>::max();
        write(value, offset, symbol); reject(value, "operation extent must remain in executable storage");
    }
    {
        auto value = healthy; const auto offset = symbol_offset(value, "codec_v1_identity");
        auto symbol = read<Elf64_Sym>(value, offset); symbol.st_size = 1;
        write(value, offset, symbol); reject(value, "identity must occupy its exact complete ABI record");
    }
    {
        auto value = healthy; const auto offset = symbol_offset(value, "codec_v1_identity");
        auto symbol = read<Elf64_Sym>(value, offset);
        const auto header = read<Elf64_Ehdr>(value, 0);
        const auto dynamic = section_offset(value, SHT_DYNAMIC);
        symbol.st_shndx = static_cast<std::uint16_t>((dynamic - header.e_shoff) / sizeof(Elf64_Shdr));
        symbol.st_value = read<Elf64_Shdr>(value, dynamic).sh_addr;
        write(value, offset, symbol); reject(value, "writable identity rejected before loader execution");
    }
    {
        auto value = healthy; const auto symbol = read<Elf64_Sym>(value, symbol_offset(value, "codec_v1_identity"));
        const auto header = read<Elf64_Ehdr>(value, 0);
        const auto section = read<Elf64_Shdr>(value, header.e_shoff + symbol.st_shndx * sizeof(Elf64_Shdr));
        const auto position = section.sh_offset + symbol.st_value - section.sh_addr;
        value.image[position + offsetof(codec_identity, schema_id)] = 'b';
        reject(value, "ELF identity must match artifact schema before platform loading");
    }
    for (const auto index : {0u, 1u, 2u, 3u}) {
        auto value = healthy; const auto table = read<Elf64_Shdr>(value, section_offset(value, SHT_GNU_HASH));
        const std::uint32_t invalid = index == 3 ? 32 : std::numeric_limits<std::uint32_t>::max();
        write(value, table.sh_offset + index * sizeof(invalid), invalid);
        reject(value, "malformed GNU hash dimensions and bloom shifts rejected");
    }
    {
        auto value = healthy; const auto table = read<Elf64_Shdr>(value, section_offset(value, SHT_GNU_HASH));
        value.image[table.sh_offset + table.sh_size - 1] ^= 1;
        reject(value, "GNU hash chain must agree with exact exported symbol names");
    }
    for (const bool invalid_symbol : {false, true}) {
        auto value = healthy; const auto table = read<Elf64_Shdr>(value, section_offset(value, SHT_RELA));
        auto relocation = read<Elf64_Rela>(value, table.sh_offset);
        relocation.r_info = invalid_symbol ? ELF64_R_INFO(std::numeric_limits<std::uint32_t>::max(), R_X86_64_JUMP_SLOT) :
            ELF64_R_INFO(0, R_X86_64_IRELATIVE);
        write(value, table.sh_offset, relocation); reject(value, "invalid relocation symbol and IFUNC resolver rejected");
    }
    for (const bool dynamic_target : {false, true}) {
        auto value = healthy; const auto table = read<Elf64_Shdr>(value, section_offset(value, SHT_RELA));
        auto relocation = read<Elf64_Rela>(value, table.sh_offset);
        relocation.r_offset = read<Elf64_Phdr>(value, program_offset(value, dynamic_target ? PT_DYNAMIC : PT_LOAD,
            dynamic_target ? 0 : PF_R | PF_X)).p_vaddr;
        write(value, table.sh_offset, relocation); reject(value, "relocations cannot rewrite code or loader metadata");
    }
    {
        auto value = healthy; value.operations.pop_back();
        reject(value, "unexpected exported operation rejected");
    }
    {
        auto value = healthy; value.operations.push_back("codec_v1_missing");
        reject(value, "missing expected operation rejected");
    }
}

[[nodiscard]] bool invoke(sdk::os::CodecModule<> module) noexcept {
    using Function = codec_status (*)(codec_call*, std::int32_t*) noexcept;
    const auto first = reinterpret_cast<Function>(module.entry(first_symbol));
    const auto second = reinterpret_cast<Function>(module.entry(second_symbol));
    std::int32_t first_output = 0, second_output = 0;
    return first && second && first(nullptr, &first_output) == CODEC_OK &&
        second(nullptr, &second_output) == CODEC_OK && first_output == bridge_value && second_output == second_value;
}

void lifecycle(const codec::Artifact& healthy, const char* executable, const char* fixture) noexcept {
    auto encoded = sdk::os::encode_codec_artifact(healthy);
    check(encoded.has_value(), "valid ELF artifact encodes");
    if (!encoded) return;
    auto decoded = sdk::os::decode_codec_artifact(*encoded);
    check(decoded && decoded->image == healthy.image && decoded->operations == healthy.operations,
          "artifact serialization preserves identity, operation names and exact ELF bytes");
    encoded->push_back(0);
    check(!sdk::os::decode_codec_artifact(*encoded), "trailing serialized bytes rejected");
    auto sealed = sdk::os::CodecFile<>::seal(healthy);
    check(sealed.has_value(), "validated ELF seals in an immutable memfd");
    if (!sealed) return;
    const int descriptor = (*sealed)->descriptor();
    check((::fcntl(descriptor, F_GET_SEALS) & immutable_seals) == immutable_seals, "all immutable file seals are present");
    const std::uint8_t byte = 0;
    check(::pwrite(descriptor, &byte, sizeof(byte), 0) == -1 && errno == EPERM, "sealed ELF bytes cannot be modified");
    auto loaded = sdk::os::CodecModule<>::load(healthy, descriptor, schema);
    if (!loaded) std::fprintf(stderr, "load failed in domain %zu\n", loaded.error().index());
    check(loaded && invoke(loaded->get()), "healthy module executes through its versioned C bridge");
    if (loaded) {
        check((*loaded)->schema_id() == schema && (*loaded)->size() == 2, "loaded schema and entry count retained");
        check(!(*loaded)->entry("codec_v1_unknown"), "unknown exact entry name has no function pointer");
    }
    auto reordered = healthy;
    std::ranges::reverse(reordered.operations);
    auto reordered_module = sdk::os::CodecModule<>::load(reordered, descriptor, schema);
    check(reordered_module && invoke(reordered_module->get()), "operation order cannot change exact-name typed binding");
    const std::string wrong_schema(schema.size(), 'b');
    const auto wrong = sdk::os::CodecModule<>::load(healthy, descriptor, wrong_schema);
    check(!wrong && wrong.error().index() == 0 && std::get<0>(wrong.error()).code == codec::Artifact::Code::invalid_abi(), "wrapper's static schema must match artifact");
    auto wrong_artifact = healthy;
    wrong_artifact.schema_id = wrong_schema;
    check(!sdk::os::CodecModule<>::load(wrong_artifact, descriptor, wrong_schema), "matching wrapper/artifact cannot bypass ELF identity check");
    for (const int seals : {0, F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL}) {
        const int unsealed = raw_file(healthy.image, seals);
        check(unsealed >= 0, "negative fixture memfd created");
        if (unsealed < 0) continue;
        const auto result = sdk::os::CodecModule<>::load(healthy, unsealed, schema);
        check(!result && result.error().index() == 0 &&
              std::get<0>(result.error()).code == codec::Artifact::Code::invalid_artifact(),
              "unsealed and partially sealed files cannot load");
        (void)::close(unsealed);
    }
    auto different = healthy.image;
    different.back() ^= 1;
    const int changed = raw_file(different, immutable_seals);
    check(changed >= 0, "different sealed fixture created");
    if (changed >= 0) {
        check(!sdk::os::CodecModule<>::load(healthy, changed, schema), "sealed file must equal the complete validated ELF image");
        (void)::close(changed);
    }
    check((::fcntl(descriptor, F_GETFD) & FD_CLOEXEC) != 0, "sealed files are close-on-exec by default");
    check((*sealed)->inherit(true).has_value() && (::fcntl(descriptor, F_GETFD) & FD_CLOEXEC) == 0,
          "bootstrap explicitly enables inheritance before exec");
    const auto text = std::to_string(descriptor);
    const pid_t child = ::fork();
    if (child == 0) {
        ::execl(executable, executable, "--inherited", fixture, text.c_str(), static_cast<char*>(nullptr));
        ::_exit(120);
    }
    int status = 0;
    const bool joined = child > 0 && ::waitpid(child, &status, 0) == child;
    check(joined && WIFEXITED(status) && WEXITSTATUS(status) == 0,
          "replacement process loads and executes the original inherited sealed descriptor");
    check((*sealed)->inherit(false).has_value() && (::fcntl(descriptor, F_GETFD) & FD_CLOEXEC) != 0,
          "inheritance can be disabled again");
    sdk::os::CodecModule<> empty;
    empty.release();
    check(!empty.entry(first_symbol) && empty.size() == 0 && empty.schema_id().empty(), "empty module reference releases safely");
}

} // namespace

extern "C" codec_status codec_v1_read_i32(codec_call*, std::int32_t* value) noexcept {
    ++bridge_calls;
    *value = bridge_value;
    return CODEC_OK;
}

int main(int argc, char** argv) noexcept {
    if (argc == 3 && std::string_view(argv[1]) == "--validate-artifact") {
        std::ifstream input(argv[2], std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
        const auto decoded = sdk::os::decode_codec_artifact(bytes);
        if (!decoded) {
            std::fprintf(stderr, "%s: %s\n", decoded.error().operation.data(), decoded.error().message.data());
            return 1;
        }
        const auto validated = sdk::os::detail::validate_codec_artifact(
            *decoded, static_cast<std::size_t>(::sysconf(_SC_PAGESIZE)));
        if (!validated) {
            std::fprintf(stderr, "%s: %s\n", validated.error().operation.data(), validated.error().message.data());
            return 1;
        }
        std::printf("Validated %zu-byte ELF with %zu operations, schema %s\n", decoded->image.size(),
                    decoded->operations.size(), decoded->schema_id.c_str());
        return 0;
    }
    if (argc == 4 && std::string_view(argv[1]) == "--inherited") {
        int descriptor = -1;
        const std::string_view text = argv[3];
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), descriptor);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) return 121;
        auto loaded = sdk::os::CodecModule<>::load(artifact(argv[2]), descriptor, schema);
        return loaded && invoke(loaded->get()) ? 0 : 122;
    }
    if (argc != 3) { std::fprintf(stderr, "usage: codec_module_test HEALTHY_DSO CONSTRUCTOR_DSO\n"); return 2; }
    const auto healthy = artifact(argv[1]);
    auto valid = sdk::os::detail::validate_codec_artifact(healthy, static_cast<std::size_t>(::sysconf(_SC_PAGESIZE)));
    if (!valid) std::fprintf(stderr, "validate: %s\n", valid.error().message.data());
    check(valid.has_value(), "host LLD fixture passes complete runtime ELF validation");
    if (!valid) return 1;
    malformed(healthy);
    const auto constructor = artifact(argv[2]);
    const auto before = bridge_calls;
    const int descriptor = raw_file(constructor.image, immutable_seals);
    check(descriptor >= 0, "constructor fixture memfd created");
    if (descriptor >= 0) {
        const auto result = sdk::os::CodecModule<>::load(constructor, descriptor, schema);
        check(!result && result.error().index() == 0 && std::get<0>(result.error()).code == codec::Artifact::Code::invalid_artifact() && bridge_calls == before,
              "actual constructor-bearing DSO is rejected without executing initialization");
        (void)::close(descriptor);
    }
    lifecycle(healthy, argv[0], argv[1]);
    std::printf("%d codec module checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
