// Optional arguments are verified local DEX fixtures in boot-class-path order.
// Parser checks always run; supplied framework files additionally exercise real
// descriptors, code-item metadata, ownership, reuse, and lazy precedence.
#include "backend/common/os/bootstrap/dex/dex_catalog.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

int checks = 0;
int failures = 0;

static_assert(std::is_nothrow_default_constructible_v<backend::common::os::detail::DexCatalog>);
static_assert(std::is_nothrow_destructible_v<backend::common::os::detail::DexCatalog>);
static_assert(noexcept(std::declval<backend::common::os::detail::DexCatalog&>().add_image(
    std::declval<const backend::common::os::detail::DexImage&>())));
static_assert(noexcept(std::declval<backend::common::os::detail::DexCatalog&>().find_method(
    std::declval<const backend::common::os::detail::SnapshotMethod&>())));
static_assert(noexcept(std::declval<const backend::common::os::detail::DexCatalog&>().method_reference(0, 0)));
static_assert(noexcept(std::declval<const backend::common::os::detail::DexCatalog&>().field_reference(0, 0)));
static_assert(noexcept(std::declval<const backend::common::os::detail::DexCatalog&>().type_reference(0, 0)));
static_assert(noexcept(std::declval<const backend::common::os::detail::DexCatalog&>().string_reference(0, 0)));

void check(bool condition, std::string_view message,
           std::source_location location = std::source_location::current()) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL " << location.line() << ": " << message << '\n';
    }
}

template <typename Value>
void check_error(const backend::common::os::detail::DexCatalog::Result<Value>& result,
                 std::string_view expected,
                 std::source_location location = std::source_location::current()) {
    check(!result && result.error().find(expected) != std::string::npos,
          expected, location);
}

[[nodiscard]] backend::common::os::detail::DexImage load_image(const char* path, unsigned index) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open local DEX fixture: " + std::string(path));
    backend::common::os::detail::DexImage image;
    image.source_path = "local-framework.jar";
    image.entry_name = index == 1 ? "classes.dex" : "classes" + std::to_string(index) + ".dex";
    image.bytes.assign(std::istreambuf_iterator<char>(input), {});
    return image;
}

void rejection_checks() {
    backend::common::os::detail::DexCatalog catalog;
    check_error(catalog.find_method({"Ljava/lang/Object;", "toString", "()Ljava/lang/String;"}),
                "class definition unavailable");
    check_error(catalog.method_reference(0, 0), "out of range");
    check_error(catalog.field_reference(0, 0), "out of range");
    check_error(catalog.type_reference(0, 0), "out of range");
    check_error(catalog.string_reference(0, 0), "out of range");
    check_error(catalog.find_method({"invalid", "method", "()V"}), "invalid method lookup");

    backend::common::os::detail::DexImage invalid{"invalid.jar", "classes.dex", std::vector<std::uint8_t>(112)};
    check(!catalog.add_image(invalid), "AOSP rejects a zero-filled fake header");
    check(catalog.retained_images() == 0 && catalog.retained_units() == 0 &&
          catalog.retained_bytes() == 0, "invalid images never enter the catalog");
    check_error(catalog.add_image(invalid, "invalid"), "required class");
    // An unknown version is rejected by the selected AOSP loader/verifier.
    const std::vector<std::uint8_t> magic{'d', 'e', 'x', '\n', '0', '9', '9', 0};
    std::ranges::copy(magic, invalid.bytes.begin());
    check(!catalog.add_image(invalid), "AOSP rejects an unsupported DEX version");
    invalid.bytes.resize(64u * 1024u * 1024u + 1u);
    check_error(catalog.add_image(invalid), "64-MiB");

    unsigned attempts = 0;
    catalog.set_class_loader([&](std::string_view owner) -> backend::common::os::detail::DexCatalog::Result<void> {
        ++attempts;
        auto nested = catalog.find_method({std::string(owner), "missing", "()V"});
        if (!nested) return std::unexpected(nested.error());
        return {};
    });
    check_error(catalog.find_method({"Ltest/Recursive;", "missing", "()V"}), "recursive class load");
    check(attempts == 1, "recursive class loading stops before a second loader callback");
    check_error(catalog.find_method({"Ltest/Recursive;", "missing", "()V"}), "recursive class load");
    check(attempts == 2, "an expected loader error releases the active load guard");
}

void fatal_callback_check() noexcept {
    const pid_t child = ::fork();
    check(child >= 0, "create isolated unexpected-exception probe");
    if (child == 0) {
        const rlimit no_core{0, 0};
        (void)::setrlimit(RLIMIT_CORE, &no_core);
        if (std::freopen("/dev/null", "w", stderr) == nullptr) ::_exit(124);
        backend::common::os::detail::DexCatalog catalog;
        // Exercise a real standard-library exception as an unexpected callback
        // failure. It must not escape the noexcept catalog as a recoverable error.
        catalog.set_class_loader([](std::string_view) -> backend::common::os::detail::DexCatalog::Result<void> {
            (void)std::vector<int>{}.at(0);
            return {};
        });
        (void)catalog.find_method({"Ltest/Unexpected;", "missing", "()V"});
        ::_exit(125);
    }
    if (child < 0) return;
    int status = 0;
    pid_t waited = -1;
    do {
        waited = ::waitpid(child, &status, 0);
    } while (waited == -1 && errno == EINTR);
    check(waited == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT,
          "unexpected callback exception terminates at the catalog boundary");
}

void local_framework_checks(int argc, char** argv) {
    if (argc == 1) return;
    using backend::common::os::detail::DexCatalog;
    const std::string application_info = "Landroid/content/pm/ApplicationInfo;";
    const std::string configuration = "Landroid/content/res/Configuration;";
    const backend::common::os::detail::SnapshotMethod writer{application_info, "writeToParcel", "(Landroid/os/Parcel;I)V"};
    const backend::common::os::detail::SnapshotMethod static_method{configuration, "needNewResources", "(II)Z"};
    auto first = load_image(argv[1], 1);
    backend::common::os::detail::DexCatalog catalog;
    auto added = catalog.add_image(first, application_info);
    check(added && *added, "the first framework DEX defines ApplicationInfo");
    if (!added || !*added) throw std::runtime_error(added ? "missing ApplicationInfo fixture" : added.error());
    check(catalog.retained_images() == 1, "one requested image is retained");
    added = catalog.add_image(first);
    check(added && *added && catalog.retained_images() == 1,
          "ordered exhaustive activation reuses the same owned image");
    std::size_t total_bytes = first.bytes.size();
    for (int index = 2; index < argc; ++index) {
        auto image = load_image(argv[index], static_cast<unsigned>(index));
        total_bytes += image.bytes.size();
        const auto loaded = catalog.add_image(image);
        check(loaded.has_value(), "each supplied framework DEX passes AOSP verification");
        if (!loaded) throw std::runtime_error(loaded.error());
    }
    check(catalog.retained_images() == static_cast<std::size_t>(argc - 1), "physical image count is exact");
    check(catalog.retained_units() >= catalog.retained_images(), "each physical image retains its contained DEX units");
    check(catalog.retained_bytes() == total_bytes, "container bytes are counted once per physical image");

    auto method = catalog.find_method(writer);
    check(method.has_value(), "ApplicationInfo declares a writeToParcel method");
    if (!method) throw std::runtime_error(method.error());
    check(method->unit == 0 && !method->is_static && method->input_words == 3,
          "AOSP CodeItem incoming words include receiver and two arguments");
    check(method->output_words.has_value(), "production methods provide outgoing CodeItem words");
    check(method->register_count >= method->input_words && !method->bytecode.empty(),
          "register metadata and bytecode are retained together");
    const std::string prefix = "local-framework.jar!/classes.dex#dex-sha1=";
    check(method->source.starts_with(prefix) && method->source.size() >= prefix.size() + 40,
          "method provenance retains the archive entry and declared DEX SHA-1");
    for (const auto& region : method->try_regions) {
        check(region.code_unit_count != 0 &&
              region.start_dex_pc < method->bytecode.size() / 2 &&
              region.code_unit_count <= method->bytecode.size() / 2 - region.start_dex_pc,
              "AOSP try ranges are bounded by the method instructions");
        for (const auto& handler : region.handlers)
            check(handler.target_dex_pc < method->bytecode.size() / 2,
                  "AOSP catch targets are bounded by the method instructions");
    }
    method = catalog.find_method({application_info, "<init>", "(Landroid/os/Parcel;)V"});
    check(method && method->input_words == 2 && !method->is_static,
          "instance constructor metadata preserves its receiver");
    method = catalog.find_method({application_info, "setVersionCode", "(J)V"});
    check(method && method->input_words == 3 && !method->is_static,
          "wide method parameters consume two DEX words");
    method = catalog.find_method(static_method);
    check(method && method->input_words == 2 && method->is_static,
          "static method metadata omits the receiver");
    check_error(catalog.find_method({application_info, "hashCode", "()I"}), "exact declared method unavailable");
    check(catalog.method_reference(0, 0).has_value(), "method ID references resolve through AOSP");
    check(catalog.field_reference(0, 0).has_value(), "field ID references resolve through AOSP");
    check(catalog.type_reference(0, 0).has_value(), "type ID references resolve through AOSP");
    check(catalog.string_reference(0, 0).has_value(), "string ID references resolve through AOSP");
    constexpr auto invalid_index = std::numeric_limits<std::uint32_t>::max();
    check_error(catalog.method_reference(0, invalid_index), "out of range");
    check_error(catalog.field_reference(invalid_index, 0), "out of range");
    check_error(catalog.type_reference(0, invalid_index), "out of range");
    check_error(catalog.string_reference(0, invalid_index), "out of range");

    if (argc >= 3) {
        backend::common::os::detail::DexCatalog discarded;
        const auto second = load_image(argv[2], 2);
        const auto absent = discarded.add_image(second, application_info);
        check(absent && !*absent, "external ApplicationInfo references do not count as a definition");
        check(discarded.retained_images() == 0 && discarded.retained_bytes() == 0,
              "a valid image without the requested class is not retained");
    }
    {
        backend::common::os::detail::DexCatalog lazy;
        unsigned loads = 0;
        lazy.set_class_loader([&](std::string_view owner) -> backend::common::os::detail::DexCatalog::Result<void> {
            ++loads;
            auto loaded = lazy.add_image(first, owner);
            if (!loaded) return std::unexpected(loaded.error());
            if (!*loaded) return std::unexpected("test class absent from fixture");
            return {};
        });
        check(lazy.find_method(writer).has_value() && lazy.find_method(writer).has_value(),
              "lazy exact lookup reuses the activated class");
        check(loads == 1 && lazy.retained_images() == 1, "one class request causes one load");
        check(lazy.find_method(static_method).has_value(), "another class activates on demand");
        check(loads == 2 && lazy.retained_images() == 1 && lazy.retained_bytes() == first.bytes.size(),
              "different requested classes share retained image bytes");
        auto changed = first;
        changed.bytes.back() ^= 1;
        check_error(lazy.add_image(changed, application_info), "content changed");
        check(lazy.retained_bytes() == first.bytes.size(), "failed image replacement preserves retained bytes");
    }
    {
        backend::common::os::detail::DexCatalog shadowed;
        auto later = first;
        later.source_path = "later-framework.jar";
        const auto later_class = shadowed.add_image(later, configuration);
        check(later_class && *later_class, "a later image can be retained for another requested class");
        shadowed.set_class_loader([&](std::string_view owner) -> backend::common::os::detail::DexCatalog::Result<void> {
            auto loaded = shadowed.add_image(first, owner);
            if (!loaded) return std::unexpected(loaded.error());
            if (!*loaded) return std::unexpected("test class absent from earlier fixture");
            return {};
        });
        auto resolved = shadowed.find_method(writer);
        check(resolved && resolved->source.starts_with("local-framework.jar!/"),
              "incidental definitions in a retained later image cannot bypass an earlier boot-path definition");
    }
    {
        backend::common::os::detail::DexCatalog owned;
        auto transient = first;
        check(owned.add_image(transient).has_value(), "the catalog accepts a transient source buffer");
        transient.bytes.clear();
        transient.bytes.shrink_to_fit();
        auto retained = owned.find_method(writer);
        check(retained && !retained->bytecode.empty(), "AOSP container ownership survives input-buffer destruction");
    }
    {
        auto malformed = first;
        malformed.entry_name = "truncated.dex";
        malformed.bytes.resize(512);
        check(!catalog.add_image(malformed), "AOSP verification rejects a truncated image");
        malformed = first;
        malformed.entry_name = "checksum-corrupt.dex";
        malformed.bytes.back() ^= 1;
        check(!catalog.add_image(malformed), "AOSP verification checks the declared DEX checksum");
        check(catalog.retained_bytes() == total_bytes, "malformed new entries do not change catalog retention");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        rejection_checks();
        fatal_callback_check();
        local_framework_checks(argc, argv);
    } catch (const std::exception& exception) {
        ++failures;
        std::cerr << exception.what() << '\n';
    }
    std::cout << "AOSP DEX catalog: " << checks << " checks, " << failures << " failures";
    if (argc == 1) std::cout << " (local framework checks not requested)";
    std::cout << '\n';
    return failures == 0 ? 0 : 1;
}
