#include <sdk/os/codec_artifact.hpp>
#include <sdk/os/codec_module.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <variant>

namespace {

namespace fixture = testing::module;
namespace contract = backend::contracts::os::ModuleLoader;
using Artifact = backend::contracts::os::CodecModule::Artifact;
using Native = fixture::Loader;
using File = sdk::os::CodecFile<>;
using Module = sdk::os::CodecModule<>;

int checks = 0;
int failures = 0;

bool check(bool value, const char* message) noexcept {
    ++checks;
    if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
    return value;
}

struct ThrowingQuery final {
    using Status = Native::Status;
    using Error = Native::Error;
    using File = Native::File;
    using Library = Native::Library;
    static bool is_process_machine(std::uint16_t) noexcept;
    // Deliberately throwing negative contract fixture.
    static std::expected<std::size_t, Error> page_size();
};
struct MissingComponent {};
struct InvalidComponent { using ModuleLoader = int; };

static_assert(!contract::Component<ThrowingQuery>);
static_assert(!contract::Provider<MissingComponent> && !contract::Provider<InvalidComponent>);
static_assert(core::Reference<File> && core::Reference<Module>);
static_assert(!std::is_copy_constructible_v<core::owned<File>> && !std::is_copy_constructible_v<core::owned<Module>>);
static_assert(std::same_as<decltype(File{}.inherit(true)), std::expected<void, Native::Error>>);
static_assert(std::same_as<decltype(File::seal(Artifact{})),
    std::expected<core::owned<File>, std::variant<Artifact::Error, Native::Error>>>);

void frontend(const Artifact& artifact) noexcept {
    const auto alive = []() noexcept {
        return std::ranges::count_if(fixture::state.files, [](const auto& file) noexcept { return file.live; });
    };
    {
        auto file = File::seal(artifact);
        if (!check(bool(file), "frontend creates and seals through the independent native component")) return;
        check(std::ranges::count(fixture::state.operations, "write") > 1 &&
              fixture::state.operations.front() == "create" && fixture::state.operations.back() == "seal",
              "frontend owns partial-write orchestration and seals after all bytes");
        const int descriptor = file->get().descriptor();
        check(bool(file->get().inherit(true)), "inheritance preserves the selected native error domain");
        {
            auto module = Module::load(artifact, descriptor, artifact.schema_id);
            if (!check(bool(module), "frontend loads through the declared library seam")) return;
            check(module->get().valid() && module->get().size() == 2 &&
                  module->get().schema_id() == artifact.schema_id, "module retains its entry table and identity");
            using Entry = codec_status (*)(codec_call*, std::int32_t*) noexcept;
            const auto entry = reinterpret_cast<Entry>(module->get().entry("codec_v1_fixture_first"));
            std::int32_t value = 0;
            check(entry && entry(nullptr, &value) == CODEC_OK && value == 73,
                  "exact-name lookup preserves the selected provider's callable address");
            check(alive() == 2, "loading retains an independent descriptor without consuming the caller's owner");
            check(!module->get().entry("unknown"), "unknown entry lookup is empty");
        }
        check(alive() == 1 && fixture::state.libraries_closed == 1,
              "releasing the module closes its library and retained descriptor once");

        const auto closed = fixture::state.files_closed;
        fixture::state.fail_open = true;
        const auto rejected = Module::load(artifact, descriptor, artifact.schema_id);
        check(!rejected && rejected.error().index() == 1 &&
              std::get<1>(rejected.error()).code == Native::Status::loader_failure() &&
              std::get<1>(rejected.error()).system_code == 59,
              "load failure retains the exact independent native status and diagnostic");
        check(alive() == 1 && fixture::state.files_closed == closed + 1,
              "failed open consumes only its duplicate and leaves the original owner alive");
        fixture::state.fail_open = false;

        fixture::state.fail_symbol = true;
        const auto missing = Module::load(artifact, descriptor, artifact.schema_id);
        check(!missing && missing.error().index() == 1 &&
              std::get<1>(missing.error()).code == Native::Status::missing_symbol() &&
              std::get<1>(missing.error()).system_code == 61,
              "symbol resolution failures preserve the selected native error");
        check(alive() == 1 && fixture::state.libraries_closed == 2,
              "failed symbol binding releases the opened library and its retained descriptor");
        fixture::state.fail_symbol = false;
    }
    check(alive() == 0 && fixture::state.duplicate_closes == 0, "all resource obligations close exactly once");

    for (const bool fail_write : {true, false}) {
        fixture::state.fail_write = fail_write;
        fixture::state.fail_seal = !fail_write;
        const auto closed = fixture::state.files_closed;
        const auto result = File::seal(artifact);
        check(!result && result.error().index() == 1 &&
              std::get<1>(result.error()).system_code == (fail_write ? 43 : 53),
              "write/seal failures retain their own native diagnostics");
        check(alive() == 0 && fixture::state.files_closed == closed + 1,
              "failed artifact creation releases the partially written descriptor");
    }
    fixture::state.fail_write = false;
    fixture::state.fail_seal = false;

#ifdef NDEBUG
    check(fixture::state.validation_reads == 0 && fixture::state.page_queries == 0 &&
          fixture::state.identity_queries == 0, "release frontend performs no ELF, descriptor or identity validation");
#else
    check(fixture::state.validation_reads > 0 && fixture::state.page_queries > 0 &&
          fixture::state.identity_queries > 0, "debug frontend applies validation through declared native facts");
    auto wrong = artifact;
    wrong.abi_version = 999;
    const auto operations = fixture::state.operations.size();
    const auto rejected = File::seal(wrong);
    check(!rejected && rejected.error().index() == 0 &&
          std::get<0>(rejected.error()).code == Artifact::Code::invalid_abi() &&
          fixture::state.operations.size() == operations, "debug policy rejects the artifact before native file creation");
#endif
}

} // namespace

int main(int argc, char** argv) noexcept {
    if (argc != 2) return 2;
    Artifact artifact;
    artifact.elf_machine = 62;
    artifact.schema_id.assign(64, 'a');
    artifact.module_name = "libcodec_fixture.so";
    artifact.operations = {"codec_v1_fixture_first", "codec_v1_fixture_second"};
    std::ifstream input(argv[1], std::ios::binary);
    artifact.image.assign(std::istreambuf_iterator<char>(input), {});
    frontend(artifact);
    auto encoded = sdk::os::encode_codec_artifact(artifact);
    check(bool(encoded), "bounded artifact format encodes in this build mode");
    if (encoded) {
        encoded->pop_back();
        check(!sdk::os::decode_codec_artifact(*encoded), "truncated serialization remains a failure in every build mode");
    }
    std::printf("Module frontend: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
