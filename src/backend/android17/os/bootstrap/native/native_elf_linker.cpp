#include "backend/android17/os/bootstrap/native/native_elf_linker.hpp"

#include "backend/android17/os/bootstrap/native/ndk_link_stub.hpp"
#include "backend/android17/os/parcel/codec_symbols.hpp"

// LLVM 17's Expected storage uses std::aligned_union, which libc++ deprecates
// in C++23. Keep this compatibility exemption inside the upstream headers.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#include <lld/Common/Driver.h>
#include <llvm/BinaryFormat/ELF.h>
#include <llvm/Object/ELF.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/SHA256.h>
#include <llvm/Support/raw_ostream.h>
#pragma clang diagnostic pop

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <linux/memfd.h>
#include <memory>
#include <mutex>
#include <optional>
#include <poll.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>
#include <utility>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

LLD_HAS_DRIVER(elf)

namespace backend::android17::os::detail {
namespace {

constexpr std::string_view binder_soname = "libbinder_ndk.so";
constexpr std::uint64_t load_alignment = 16 * 1024;
constexpr std::size_t max_link_input = 8 * 1024 * 1024;
constexpr std::size_t link_pipe_chunk_bytes = 16 * 1024;
constexpr int link_io_poll_timeout_ms = 50;

struct ElfPolicy {
    std::span<const std::string_view> imports;
    std::span<const std::string_view> functions;
    bool binder_dependency = false;
    bool codec_identity = false;
};

// LLD flushes this stream before its explicit fatal _Exit path. Keep those
// diagnostics visible without installing LLVM's process-wide signal handlers
// over the still-running Android runtime. Ordinary errors also retain a bounded
// message for the caller. Buffering groups the formatter's small writes.
class LinkDiagnostics final : public llvm::raw_ostream {
public:
    explicit LinkDiagnostics(std::string& text) : text_(text) { SetBufferSize(chunk_bytes); }
    ~LinkDiagnostics() override { flush(); }

private:
    void write_impl(const char* data, std::size_t size) override {
        const std::size_t count = std::min(size, max_bytes - text_.size());
        text_.append(data, count);
#if defined(__ANDROID__)
        for (std::size_t offset = 0; offset < count; offset += chunk_bytes) {
            const auto length = std::min(chunk_bytes, count - offset);
            __android_log_print(ANDROID_LOG_ERROR, "ExecAppBootstrap",
                "event=embedded_lld_diagnostic message=%.*s", static_cast<int>(length), data + offset);
        }
        if (count < size && !truncated_)
            __android_log_print(ANDROID_LOG_ERROR, "ExecAppBootstrap",
                "event=embedded_lld_diagnostic truncated=true limit_bytes=%zu", max_bytes);
#endif
        truncated_ |= count < size;
    }

    [[nodiscard]] std::uint64_t current_pos() const override { return text_.size(); }

    static constexpr std::size_t chunk_bytes = 1024;
    static constexpr std::size_t max_bytes = 8192;
    std::string& text_;
    bool truncated_ = false;
};

std::unexpected<std::string> failure(std::string message) noexcept {
    return std::unexpected(std::move(message));
}

std::unexpected<std::string> system_failure(std::string_view operation) noexcept {
    const int code = errno;
    return failure(std::string(operation) + ": " + std::strerror(code) +
                   " (errno=" + std::to_string(code) + ")");
}

class LinkFile {
public:
    explicit LinkFile(int fd = -1) noexcept : fd_(fd) {}
    ~LinkFile() noexcept { if (fd_ >= 0) ::close(fd_); }
    LinkFile(const LinkFile&) = delete;
    LinkFile& operator=(const LinkFile&) = delete;
    LinkFile(LinkFile&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    LinkFile& operator=(LinkFile&& other) noexcept {
        if (this != &other) {
            if (fd_ >= 0) ::close(fd_);
            fd_ = std::exchange(other.fd_, -1);
        }
        return *this;
    }
    [[nodiscard]] int get() const noexcept { return fd_; }
    [[nodiscard]] std::string path() const noexcept { return "/proc/self/fd/" + std::to_string(fd_); }

private:
    int fd_;
};

std::expected<LinkFile, std::string> create_link_file(const char* name) noexcept {
    const int fd = static_cast<int>(::syscall(SYS_memfd_create, name,
                                             MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (fd < 0) return system_failure("creating linker memfd");
    return LinkFile(fd);
}

// Android may permit access to an existing memfd while denying a pathname
// reopen. LLVM reads a pipe to EOF into its owned MemoryBuffer, then LLD parses
// that buffer without seeking or reopening our positional object/stub input.
// The borrowed bytes stay alive until the producer has been stopped and joined.
class LinkInputPipe final {
public:
    [[nodiscard]] static std::expected<std::unique_ptr<LinkInputPipe>, std::string> create(
        std::span<const std::uint8_t> bytes) noexcept {
        if (bytes.empty() || bytes.size() > max_link_input)
            return failure("empty or oversized native linker input");
        std::array<int, 2> descriptors{};
        if (::pipe2(descriptors.data(), O_CLOEXEC) < 0)
            return system_failure("creating ELF input pipe");
        LinkFile reader(descriptors[0]);
        LinkFile writer(descriptors[1]);
        // LLD's read end remains blocking; only the producer needs cancellable
        // backpressure when LLD rejects its arguments or another input first.
        const int flags = ::fcntl(writer.get(), F_GETFL);
        if (flags < 0 || ::fcntl(writer.get(), F_SETFL, flags | O_NONBLOCK) < 0)
            return system_failure("configuring ELF input pipe");
        auto result = std::make_unique<LinkInputPipe>(std::move(reader));
        result->worker_ = std::jthread(
            [self = result.get(), output = std::move(writer), bytes](std::stop_token stop) noexcept {
                self->produce(output.get(), bytes, stop);
                // The producer owns the sole write end. Closing it here gives
                // LLVM EOF even though our original read end is still alive.
            });
        return result;
    }

    explicit LinkInputPipe(LinkFile reader) noexcept : reader_(std::move(reader)) {}
    ~LinkInputPipe() noexcept { finish_io(); }
    LinkInputPipe(const LinkInputPipe&) = delete;
    LinkInputPipe& operator=(const LinkInputPipe&) = delete;

    [[nodiscard]] std::string path() const noexcept { return reader_.path(); }
    [[nodiscard]] std::expected<void, std::string> finish() noexcept {
        finish_io();
        if (io_error_ != 0)
            return failure("streaming ELF linker input: " + std::string(std::strerror(io_error_)) +
                           " (errno=" + std::to_string(io_error_) + ")");
        if (!complete_) return failure("ELF linker did not consume its complete input stream");
        return {};
    }

private:
    void finish_io() noexcept {
        if (worker_.joinable()) {
            worker_.request_stop();
            worker_.join();
        }
        // reader_ outlives the worker: writes cannot raise SIGPIPE even if
        // LLD failed before opening its own read descriptor.
    }

    void produce(int output, std::span<const std::uint8_t> bytes, std::stop_token stop) noexcept {
        std::size_t offset = 0;
        while (offset < bytes.size() && !stop.stop_requested()) {
            const auto remaining = std::min(link_pipe_chunk_bytes, bytes.size() - offset);
            const ssize_t count = ::write(output, bytes.data() + offset, remaining);
            if (count > 0) {
                offset += static_cast<std::size_t>(count);
                continue;
            }
            if (count < 0 && errno == EINTR) continue;
            if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                pollfd descriptor{output, POLLOUT, 0};
                if (::poll(&descriptor, 1, link_io_poll_timeout_ms) >= 0 || errno == EINTR) continue;
            }
            io_error_ = count == 0 ? EIO : errno;
            return;
        }
        complete_ = offset == bytes.size();
    }

    LinkFile reader_;
    std::jthread worker_;
    int io_error_ = 0;
    bool complete_ = false;
};

// LLD17's early tryCreateFile probe always attempts a sibling temporary file
// for regular files, even with --no-mmap-output-file. A pipe is an upstream-
// supported stream destination: splice it into the open output memfd while linking.
// This keeps every ELF byte in memory without patching LLD or redirecting the
// process's stdout. No worker survives this object's destruction or exec.
class LinkOutputPipe {
public:
    [[nodiscard]] static std::expected<std::unique_ptr<LinkOutputPipe>, std::string> create(int output) noexcept {
        std::array<int, 2> descriptors{};
        if (::pipe2(descriptors.data(), O_CLOEXEC) < 0)
            return system_failure("creating ELF output pipe");
        LinkFile reader(descriptors[0]);
        LinkFile writer(descriptors[1]);
        const int flags = ::fcntl(reader.get(), F_GETFL);
        if (flags < 0 || ::fcntl(reader.get(), F_SETFL, flags | O_NONBLOCK) < 0)
            return system_failure("configuring ELF output pipe");
        auto result = std::make_unique<LinkOutputPipe>(std::move(writer));
        result->worker_ = std::jthread(
            [self = result.get(), input = std::move(reader), output](std::stop_token stop) noexcept {
                self->drain(input.get(), output, stop);
            });
        return result;
    }

    ~LinkOutputPipe() noexcept { finish_io(); }
    explicit LinkOutputPipe(LinkFile writer) noexcept : writer_(std::move(writer)) {}
    LinkOutputPipe(const LinkOutputPipe&) = delete;
    LinkOutputPipe& operator=(const LinkOutputPipe&) = delete;

    [[nodiscard]] std::string path() const noexcept { return writer_.path(); }
    [[nodiscard]] std::expected<void, std::string> finish() noexcept {
        finish_io();
        if (oversized_) return failure("linked ELF stream exceeded its image limit");
        if (io_error_ != 0)
            return failure("splicing linked ELF to memfd: " + std::string(std::strerror(io_error_)) +
                           " (errno=" + std::to_string(io_error_) + ")");
        return {};
    }

private:
    void finish_io() noexcept {
        writer_ = LinkFile{};
        if (worker_.joinable()) {
            worker_.request_stop();
            worker_.join();
        }
    }

    void drain(int input, int output, std::stop_token stop) noexcept {
        std::array<std::uint8_t, link_pipe_chunk_bytes> discarded{};
        loff_t offset = 0;
        for (;;) {
            const bool discard = io_error_ != 0 || static_cast<std::uint64_t>(offset) >= kMaxNativeCodeBytes;
            // Do not reopen the memfd or copy the successful stream through a
            // userspace buffer. Keep draining on errors/overflow so LLD cannot
            // block on a full pipe while returning its own diagnostics.
            const ssize_t count = discard ? ::read(input, discarded.data(), discarded.size())
                : ::splice(input, nullptr, output, &offset,
                    std::min(link_pipe_chunk_bytes, kMaxNativeCodeBytes - static_cast<std::size_t>(offset)),
                    SPLICE_F_MOVE | SPLICE_F_NONBLOCK);
            if (count > 0) {
                if (discard && io_error_ == 0) oversized_ = true;
                continue;
            }
            if (count == 0) return;
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                // After LLD has returned, drain available bytes and finish
                // even if an unsuccessful invocation retained a writer.
                if (stop.stop_requested()) return;
                pollfd descriptor{input, POLLIN, 0};
                if (::poll(&descriptor, 1, link_io_poll_timeout_ms) >= 0 || errno == EINTR) continue;
            }
            if (io_error_ == 0) io_error_ = errno;
            if (discard) return;
        }
    }

    LinkFile writer_;
    std::jthread worker_;
    int io_error_ = 0;
    bool oversized_ = false;
};

std::expected<std::vector<std::uint8_t>, std::string> read_output(int fd) {
    struct stat info {};
    if (::fstat(fd, &info) < 0) return system_failure("sizing linked ELF");
    if (!S_ISREG(info.st_mode) || info.st_size <= 0 ||
        static_cast<std::uint64_t>(info.st_size) > kMaxNativeCodeBytes)
        return failure("linked ELF is empty or exceeds its image limit");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(info.st_size));
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const ssize_t count = ::pread(fd, bytes.data() + offset, bytes.size() - offset,
                                      static_cast<off_t>(offset));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return system_failure("reading linked ELF");
        if (count == 0) return failure("linked ELF was truncated while reading");
        offset += static_cast<std::size_t>(count);
    }
    return bytes;
}

std::string module_name(std::span<const std::uint8_t> object) {
    const auto hash = llvm::SHA256::hash(llvm::ArrayRef(object.data(), object.size()));
    constexpr std::string_view digits = "0123456789abcdef";
    std::string name = "libjavaless_parcel_";
    for (const std::uint8_t byte : hash) {
        name += digits[byte >> 4];
        name += digits[byte & 15];
    }
    return name + ".so";
}

std::expected<std::string_view, std::string> dynamic_string(
    llvm::StringRef strings, std::uint64_t offset) {
    if (offset >= strings.size()) return failure("ELF dynamic string is out of bounds");
    const auto suffix = strings.substr(static_cast<std::size_t>(offset));
    const std::size_t end = suffix.find('\0');
    if (end == llvm::StringRef::npos) return failure("ELF dynamic string is unterminated");
    return std::string_view(suffix.data(), end);
}

std::expected<void, std::string> validate_stub(
    std::span<const std::uint8_t> image, NativeParcelArchitecture architecture) {
    auto object = llvm::object::ELF64LEFile::create(
        llvm::StringRef(reinterpret_cast<const char*>(image.data()), image.size()));
    if (!object) return failure("NDK link stub: " + llvm::toString(object.takeError()));
    const auto& elf = *object;
    const auto& identification = elf.getHeader();
    if (!identification.checkMagic() || identification.getFileClass() != llvm::ELF::ELFCLASS64 ||
        identification.getDataEncoding() != llvm::ELF::ELFDATA2LSB)
        return failure("NDK link stub is not a little-endian ELF64 image");
    const auto machine = architecture == NativeParcelArchitecture::AArch64
        ? llvm::ELF::EM_AARCH64 : llvm::ELF::EM_X86_64;
    if (elf.getHeader().e_type != llvm::ELF::ET_DYN || elf.getHeader().e_machine != machine)
        return failure("NDK link stub has the wrong ELF type or architecture");
    auto sections = elf.sections();
    if (!sections) return failure(llvm::toString(sections.takeError()));
    std::optional<llvm::StringRef> strings;
    for (const auto& section : *sections) {
        if (section.sh_type != llvm::ELF::SHT_DYNAMIC) continue;
        if (strings) return failure("NDK link stub has multiple dynamic tables");
        auto table = elf.getLinkAsStrtab(section);
        if (!table) return failure(llvm::toString(table.takeError()));
        strings = *table;
    }
    auto dynamic = elf.dynamicEntries();
    if (!dynamic) return failure(llvm::toString(dynamic.takeError()));
    if (!strings) return failure("NDK link stub lacks dynamic strings");
    std::size_t sonames = 0;
    for (const auto& entry : *dynamic) {
        if (entry.d_tag != llvm::ELF::DT_SONAME) continue;
        auto name = dynamic_string(*strings, entry.d_un.d_val);
        if (!name) return std::unexpected(name.error());
        if (*name != binder_soname) return failure("NDK link stub has an unexpected SONAME");
        ++sonames;
    }
    if (sonames != 1) return failure("NDK link stub lacks a unique SONAME");
    return {};
}

}  // namespace

namespace {

std::expected<void, std::string> validate_elf(
    std::span<const std::uint8_t> image, std::string_view expected_name,
    NativeParcelArchitecture architecture, const ElfPolicy& policy) noexcept {
    using namespace llvm::ELF;
    if (architecture != NativeParcelArchitecture::AArch64 && architecture != NativeParcelArchitecture::X86_64)
        return failure("unsupported native ELF architecture");
    if (image.empty() || image.size() > kMaxNativeCodeBytes)
        return failure("empty or oversized native ELF image");
    auto object = llvm::object::ELF64LEFile::create(
        llvm::StringRef(reinterpret_cast<const char*>(image.data()), image.size()));
    if (!object) return failure("native ELF: " + llvm::toString(object.takeError()));
    const auto& elf = *object;
    const auto& identification = elf.getHeader();
    if (!identification.checkMagic() || identification.getFileClass() != ELFCLASS64 ||
        identification.getDataEncoding() != ELFDATA2LSB)
        return failure("native reader is not a little-endian ELF64 image");
    const auto machine = architecture == NativeParcelArchitecture::AArch64 ? EM_AARCH64 : EM_X86_64;
    if (elf.getHeader().e_type != ET_DYN || elf.getHeader().e_machine != machine ||
        elf.getHeader().e_version != EV_CURRENT)
        return failure("native ELF type, architecture, or version mismatch");
    auto headers = elf.program_headers();
    if (!headers) return failure(llvm::toString(headers.takeError()));
    bool stack = false;
    bool relro = false;
    std::size_t loads = 0;
    for (const auto& header : *headers) {
        if (header.p_type == PT_INTERP || header.p_type == PT_TLS)
            return failure("native reader ELF contains an interpreter or TLS segment");
        if (header.p_type == PT_GNU_STACK) {
            if (header.p_flags & PF_X) return failure("native reader ELF requests an executable stack");
            stack = true;
        }
        if (header.p_type == PT_GNU_RELRO) relro = true;
        if (header.p_type != PT_LOAD) continue;
        ++loads;
        if ((header.p_flags & (PF_W | PF_X)) == (PF_W | PF_X))
            return failure("native reader ELF has a writable executable segment");
        if (header.p_filesz > header.p_memsz || header.p_offset > image.size() ||
            header.p_filesz > image.size() - header.p_offset ||
            header.p_memsz > kMaxNativeCodeBytes ||
            header.p_vaddr > std::numeric_limits<std::uint64_t>::max() - header.p_memsz)
            return failure("native reader ELF has an invalid load range");
        const std::uint64_t alignment = header.p_align;
        if (alignment < load_alignment || (alignment & (alignment - 1)) != 0 ||
            header.p_offset % alignment != header.p_vaddr % alignment)
            return failure("native reader ELF is not compatible with 16 KiB load alignment");
    }
    if (!stack || !relro || loads == 0)
        return failure("native reader ELF lacks load, non-executable-stack, or RELRO metadata");

    auto sections = elf.sections();
    if (!sections) return failure(llvm::toString(sections.takeError()));
    std::optional<llvm::StringRef> strings;
    for (const auto& section : *sections) {
        if (section.sh_type == SHT_INIT_ARRAY || section.sh_type == SHT_FINI_ARRAY ||
            section.sh_type == SHT_PREINIT_ARRAY)
            return failure("native reader ELF contains constructor/destructor sections");
        if (section.sh_type != SHT_DYNAMIC) continue;
        if (strings) return failure("native reader ELF contains multiple dynamic tables");
        auto table = elf.getLinkAsStrtab(section);
        if (!table) return failure(llvm::toString(table.takeError()));
        strings = *table;
    }
    if (!strings) return failure("native reader ELF lacks dynamic strings");
    auto dynamic = elf.dynamicEntries();
    if (!dynamic) return failure(llvm::toString(dynamic.takeError()));
    std::size_t needed = 0;
    std::size_t sonames = 0;
    bool bind_now = false;
    for (const auto& entry : *dynamic) {
        const auto tag = entry.d_tag;
        const std::uint64_t value = entry.d_un.d_val;
        if (tag == DT_INIT || tag == DT_FINI || tag == DT_INIT_ARRAY || tag == DT_FINI_ARRAY ||
            tag == DT_PREINIT_ARRAY || tag == DT_TEXTREL || tag == DT_RPATH || tag == DT_RUNPATH)
            return failure("native reader ELF contains initialization, text relocations, or a search path");
        if (tag == DT_FLAGS && (value & DF_TEXTREL))
            return failure("native reader ELF requires text relocations");
        if (tag == DT_BIND_NOW || (tag == DT_FLAGS && (value & DF_BIND_NOW)) ||
            (tag == DT_FLAGS_1 && (value & DF_1_NOW))) bind_now = true;
        if (tag != DT_NEEDED && tag != DT_SONAME) continue;
        auto name = dynamic_string(*strings, value);
        if (!name) return std::unexpected(name.error());
        if (tag == DT_NEEDED) {
            if (!policy.binder_dependency || *name != binder_soname)
                return failure("native reader ELF has an unexpected dependency");
            ++needed;
        } else {
            if (*name != expected_name) return failure("native reader ELF SONAME mismatch");
            ++sonames;
        }
    }
    if (needed != (policy.binder_dependency ? 1u : 0u) || sonames != 1 || !bind_now)
        return failure("native reader ELF dependency, SONAME, or eager-binding contract mismatch");

    const llvm::object::ELF64LE::Shdr* symbol_table = nullptr;
    for (const auto& section : *sections) {
        if (section.sh_type != SHT_DYNSYM) continue;
        if (symbol_table) return failure("native reader ELF has multiple dynamic symbol tables");
        symbol_table = &section;
    }
    if (!symbol_table) return failure("native reader ELF lacks dynamic symbols");
    auto symbols = elf.symbols(symbol_table);
    if (!symbols) return failure(llvm::toString(symbols.takeError()));
    auto symbol_names = elf.getStringTableForSymtab(*symbol_table);
    if (!symbol_names) return failure(llvm::toString(symbol_names.takeError()));
    if (symbols->empty() || (*symbols)[0].st_name != 0 || (*symbols)[0].st_value != 0 ||
        (*symbols)[0].st_size != 0 || (*symbols)[0].st_info != 0 ||
        (*symbols)[0].st_other != 0 || (*symbols)[0].st_shndx != SHN_UNDEF)
        return failure("native reader ELF lacks its null dynamic symbol");
    std::vector<bool> entries(policy.functions.size(), false);
    std::size_t identities = 0;
    for (const auto& symbol : symbols->drop_front()) {
        auto name = symbol.getName(*symbol_names);
        if (!name) return failure(llvm::toString(name.takeError()));
        if (symbol.st_shndx == SHN_UNDEF) {
            if (std::ranges::find(policy.imports, std::string_view{name->data(), name->size()}) == policy.imports.end())
                return failure("native reader ELF imports an unexpected symbol: " + name->str());
            continue;
        }
        const std::uint64_t address = symbol.st_value;
        const auto contains = [&](const auto& header) noexcept {
            return address >= header.p_vaddr && address - header.p_vaddr < header.p_filesz &&
                symbol.st_size <= header.p_filesz - (address - header.p_vaddr);
        };
        if (policy.codec_identity && std::string_view{name->data(), name->size()} == codec_identity_symbol) {
            const bool readonly = std::ranges::any_of(*headers, [&](const auto& header) noexcept {
                return header.p_type == PT_LOAD && (header.p_flags & PF_R) &&
                    !(header.p_flags & (PF_W | PF_X)) && contains(header);
            });
            if (symbol.getType() != STT_OBJECT || symbol.st_size != codec_identity_size || !readonly)
                return failure("native codec identity is not a bounded read-only object");
            ++identities;
            continue;
        }
        const auto found = std::ranges::find(policy.functions, std::string_view{name->data(), name->size()});
        if (found == policy.functions.end())
            return failure("native reader ELF exports an unexpected symbol: " + name->str());
        const auto index = static_cast<std::size_t>(found - policy.functions.begin());
        if (entries[index]) return failure("native reader ELF repeats an entrypoint");
        const bool executable = std::ranges::any_of(*headers, [&](const auto& header) noexcept {
            return header.p_type == PT_LOAD && (header.p_flags & PF_X) &&
                contains(header);
        });
        if (symbol.getType() != STT_FUNC || !executable)
            return failure("native reader ELF entrypoint is not an executable function");
        entries[index] = true;
    }
    if (!std::ranges::all_of(entries, [](bool present) noexcept { return present; }) ||
        identities != (policy.codec_identity ? 1u : 0u))
        return failure("native reader ELF lacks its exact entrypoints or ABI identity");
    return {};
}

std::expected<NativeElfImage, std::string> link_elf(
    std::span<const std::uint8_t> object, NativeParcelArchitecture architecture,
    const ElfPolicy& policy, std::span<const std::uint8_t> binder_stub = {}) noexcept {
    if (architecture != NativeParcelArchitecture::AArch64 &&
        architecture != NativeParcelArchitecture::X86_64)
        return failure("unsupported native linker architecture");
    // The generated file is validated, inherited, and loaded on this same
    // kernel. LLD17 rounds RELRO to common-page-size without extending the
    // final PT_LOAD to match. Using 16 KiB unconditionally can make a 4 KiB
    // loader protect an unmapped tail. Keep maximum alignment at 16 KiB while
    // matching the protection boundary to the actual executing kernel.
    const long page_size = ::sysconf(_SC_PAGESIZE);
    if (page_size != 4096 && page_size != 16384)
        return failure("unsupported native reader kernel page size: " + std::to_string(page_size));
    const std::string common_page_size = "common-page-size=" + std::to_string(page_size);
    auto source = LinkInputPipe::create(object);
    if (!source) return std::unexpected(source.error());
    std::unique_ptr<LinkInputPipe> library;
    if (policy.binder_dependency) {
        auto stub_valid = validate_stub(binder_stub, architecture);
        if (!stub_valid) return std::unexpected(stub_valid.error());
        auto input = LinkInputPipe::create(binder_stub);
        if (!input) return std::unexpected(input.error());
        library = std::move(*input);
    }
    auto output = create_link_file("javaless-linked-parcel");
    if (!output) return std::unexpected(output.error());
    auto pipe = LinkOutputPipe::create(output->get());
    if (!pipe) return std::unexpected(pipe.error());
    NativeElfImage result{module_name(object), {}};
    const std::string source_path = (*source)->path();
    const std::string library_path = library ? library->path() : std::string{};
    const std::string output_path = (*pipe)->path();
    std::vector<const char*> arguments{
        "ld.lld", "-shared", "--no-mmap-output-file",
        "--threads=1", "--error-limit=8", "--hash-style=gnu", "--build-id=sha1",
        "--strip-all", "-z", "now", "-z", "relro", "-z", "noexecstack", "-z", "text",
        "-z", "max-page-size=16384", "-z", common_page_size.c_str(),
        "-soname", result.module_name.c_str(), "-o", output_path.c_str(),
        source_path.c_str()};
    if (library) {
        arguments.insert(arguments.end(), {"--no-undefined", "--no-as-needed", library_path.c_str()});
    }
    // Typed codecs deliberately resolve the closed C-bridge import set from
    // the replacement executable. Validate every unresolved dynamic symbol
    // below; omitting --no-undefined does not permit arbitrary dependencies.
    // LLD's drivers use process-global context, so serialize calls. Keep LLVM
    // CrashRecovery disabled: enabling it replaces ART's signal handlers.
    // Ordinary diagnostics return; an internal fatal LLD error can terminate
    // bootstrap. Still honor canRunAgain whenever the public API returns it.
    static std::mutex linker_mutex;
    static bool reusable = true;
    std::string standard_output;
    std::string diagnostic;
    llvm::raw_string_ostream output_stream(standard_output);
    LinkDiagnostics error_stream(diagnostic);
    {
        const std::lock_guard guard(linker_mutex);
        if (!reusable) return failure("embedded ELF linker cannot run again after a fatal error");
        const std::array drivers{lld::DriverDef{lld::Gnu, &lld::elf::link}};
        const auto linked = lld::lldMain(arguments, output_stream, error_stream, drivers);
        reusable = linked.canRunAgain;
        if (linked.retCode != 0 || !linked.canRunAgain) {
            error_stream.flush();
            return failure("embedded LLD failed (code=" + std::to_string(linked.retCode) +
                ", reusable=" + (linked.canRunAgain ? "true" : "false") + "): " + diagnostic);
        }
    }
    auto consumed = (*source)->finish();
    if (!consumed) return std::unexpected(consumed.error());
    if (library) {
        consumed = library->finish();
        if (!consumed) return std::unexpected(consumed.error());
    }
    auto copied = (*pipe)->finish();
    if (!copied) return std::unexpected(copied.error());
    auto bytes = read_output(output->get());
    if (!bytes) return std::unexpected(bytes.error());
    result.bytes = std::move(*bytes);
    auto valid = validate_elf(result.bytes, result.module_name, architecture, policy);
    if (!valid) return std::unexpected(valid.error());
    return result;
}

constexpr std::array legacy_imports{std::string_view{"AParcel_readInt32"}, std::string_view{"AParcel_readInt64"}};
constexpr std::array legacy_functions{std::string_view{kNativeParcelEntryName}};
constexpr ElfPolicy legacy_policy{legacy_imports, legacy_functions, true, false};

[[nodiscard]] bool valid_codec_operations(std::span<const std::string_view> names) noexcept {
    if (names.empty() || names.size() > max_codec_operations) return false;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto name = names[i];
        if (!name.starts_with("javaless_codec_v1_") || name.size() > 1024 || name == codec_identity_symbol ||
            std::ranges::find(codec_bridge_symbols, name) != codec_bridge_symbols.end() ||
            !std::ranges::all_of(name, [](char value) noexcept {
                return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
                    (value >= '0' && value <= '9') || value == '_';
            }) || std::ranges::find(names.first(i), name) != names.first(i).end()) return false;
    }
    return true;
}

} // namespace

std::expected<NativeElfImage, std::string> link_native_parcel_elf(
    std::span<const std::uint8_t> object, NativeParcelArchitecture architecture) noexcept {
    return link_elf(object, architecture, legacy_policy, embedded_binder_link_stub());
}

std::expected<void, std::string> validate_native_parcel_elf(
    std::span<const std::uint8_t> image, std::string_view name,
    NativeParcelArchitecture architecture) noexcept {
    return validate_elf(image, name, architecture, legacy_policy);
}

std::expected<NativeElfImage, std::string> link_native_codec_elf(
    std::span<const std::uint8_t> object, NativeParcelArchitecture architecture,
    std::span<const std::string_view> operations) noexcept {
    if (!valid_codec_operations(operations)) return failure("invalid native codec operation symbols");
    return link_elf(object, architecture, {codec_bridge_symbols, operations, false, true});
}

std::expected<void, std::string> validate_native_codec_elf(
    std::span<const std::uint8_t> image, std::string_view name,
    NativeParcelArchitecture architecture, std::span<const std::string_view> operations) noexcept {
    if (!valid_codec_operations(operations)) return failure("invalid native codec operation symbols");
    return validate_elf(image, name, architecture, {codec_bridge_symbols, operations, false, true});
}

}  // namespace backend::android17::os::detail
