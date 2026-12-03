#pragma once

#include <cstddef>
#include <cstdint>

namespace sdk::os::detail::elf {

// The fixed ELF64 little-endian file format used by the debug verifier. These
// are copied records, never views of native objects. Keeping the byte format
// here avoids importing an OS header or a native loader into the frontend.
struct Header {
    unsigned char e_ident[16];
    std::uint16_t e_type, e_machine;
    std::uint32_t e_version;
    std::uint64_t e_entry, e_phoff, e_shoff;
    std::uint32_t e_flags;
    std::uint16_t e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx;
};
struct ProgramHeader {
    std::uint32_t p_type, p_flags;
    std::uint64_t p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align;
};
struct SectionHeader {
    std::uint32_t sh_name, sh_type;
    std::uint64_t sh_flags, sh_addr, sh_offset, sh_size;
    std::uint32_t sh_link, sh_info;
    std::uint64_t sh_addralign, sh_entsize;
};
struct Dynamic {
    std::int64_t d_tag;
    union { std::uint64_t d_val, d_ptr; } d_un;
};
struct Symbol {
    std::uint32_t st_name;
    unsigned char st_info, st_other;
    std::uint16_t st_shndx;
    std::uint64_t st_value, st_size;
};
struct Relocation {
    std::uint64_t r_offset, r_info;
    std::int64_t r_addend;
};
static_assert(sizeof(Header) == 64 && sizeof(ProgramHeader) == 56 && sizeof(SectionHeader) == 64);
static_assert(sizeof(Dynamic) == 16 && sizeof(Symbol) == 24 && sizeof(Relocation) == 24);
static_assert(offsetof(Header, e_phoff) == 32 && offsetof(Symbol, st_value) == 8);

inline constexpr char magic[] = "\177ELF";
inline constexpr std::size_t magic_size = 4;
inline constexpr auto df_1_now = 1;
inline constexpr auto df_bind_now = 8;
inline constexpr auto dt_bind_now = 24;
inline constexpr auto dt_flags = 30;
inline constexpr auto dt_flags_1 = 1879048187;
inline constexpr auto dt_gnu_hash = 1879047925;
inline constexpr auto dt_jmprel = 23;
inline constexpr auto dt_null = 0;
inline constexpr auto dt_pltgot = 3;
inline constexpr auto dt_pltrel = 20;
inline constexpr auto dt_pltrelsz = 2;
inline constexpr auto dt_rela = 7;
inline constexpr auto dt_relacount = 1879048185;
inline constexpr auto dt_relaent = 9;
inline constexpr auto dt_relasz = 8;
inline constexpr auto dt_soname = 14;
inline constexpr auto dt_strsz = 10;
inline constexpr auto dt_strtab = 5;
inline constexpr auto dt_syment = 11;
inline constexpr auto dt_symtab = 6;
inline constexpr auto ei_class = 4;
inline constexpr auto ei_data = 5;
inline constexpr auto ei_version = 6;
inline constexpr auto elfclass64 = 2;
inline constexpr auto elfdata2lsb = 1;
inline constexpr auto em_aarch64 = 183;
inline constexpr auto em_x86_64 = 62;
inline constexpr auto et_dyn = 3;
inline constexpr auto ev_current = 1;
inline constexpr auto pf_r = 4;
inline constexpr auto pf_w = 2;
inline constexpr auto pf_x = 1;
inline constexpr auto pt_dynamic = 2;
inline constexpr auto pt_gnu_eh_frame = 1685382480;
inline constexpr auto pt_gnu_property = 1685382483;
inline constexpr auto pt_gnu_relro = 1685382482;
inline constexpr auto pt_gnu_stack = 1685382481;
inline constexpr auto pt_load = 1;
inline constexpr auto pt_note = 4;
inline constexpr auto pt_null = 0;
inline constexpr auto pt_phdr = 6;
inline constexpr auto r_aarch64_glob_dat = 1025;
inline constexpr auto r_aarch64_jump_slot = 1026;
inline constexpr auto r_aarch64_relative = 1027;
inline constexpr auto r_x86_64_glob_dat = 6;
inline constexpr auto r_x86_64_jump_slot = 7;
inline constexpr auto r_x86_64_relative = 8;
inline constexpr auto shf_alloc = 2;
inline constexpr auto shf_execinstr = 4;
inline constexpr auto shf_info_link = 64;
inline constexpr auto shf_tls = 1024;
inline constexpr auto shf_write = 1;
inline constexpr auto shn_undef = 0;
inline constexpr auto sht_dynamic = 6;
inline constexpr auto sht_dynsym = 11;
inline constexpr auto sht_fini_array = 15;
inline constexpr auto sht_gnu_hash = 1879048182;
inline constexpr auto sht_init_array = 14;
inline constexpr auto sht_nobits = 8;
inline constexpr auto sht_preinit_array = 16;
inline constexpr auto sht_progbits = 1;
inline constexpr auto sht_rel = 9;
inline constexpr auto sht_rela = 4;
inline constexpr auto sht_strtab = 3;
inline constexpr auto stb_global = 1;
inline constexpr auto stt_func = 2;
inline constexpr auto stt_notype = 0;
inline constexpr auto stt_object = 1;
inline constexpr auto stv_default = 0;
inline constexpr auto stv_protected = 3;

[[nodiscard]] constexpr std::uint8_t symbol_binding(std::uint8_t info) noexcept { return info >> 4; }
[[nodiscard]] constexpr std::uint8_t symbol_type(std::uint8_t info) noexcept { return info & 15; }
[[nodiscard]] constexpr std::uint32_t relocation_symbol(std::uint64_t info) noexcept { return info >> 32; }
[[nodiscard]] constexpr std::uint32_t relocation_type(std::uint64_t info) noexcept { return info & UINT32_MAX; }

} // namespace sdk::os::detail::elf
