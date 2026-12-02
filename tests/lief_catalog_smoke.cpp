// Native catalog checks. Optional arguments are local extracted DEX files in
// boot-class-path/multidex order; no device framework or captured Parcel is
// redistributed with this test. The supplied Android 17 framework has five.
#include "bootstrap/lief_catalog.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition) do { ++checks; if (!(condition)) { \
    ++failures; std::cerr << "FAIL " << __LINE__ << ": " #condition "\n"; \
} } while (0)

execapp::DexImage LoadImage(const char* path, unsigned index) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open local DEX fixture: " + std::string(path));
    execapp::DexImage image;
    image.source_path = "local-framework.jar";
    image.entry_name = index == 1 ? "classes.dex" : "classes" + std::to_string(index) + ".dex";
    image.bytes.assign(std::istreambuf_iterator<char>(input), {});
    return image;
}

void InstructionChecks() {
    using execapp::LiefCatalog;
    CHECK(LiefCatalog::InstructionSize({}, 0) == 0);
    CHECK(LiefCatalog::InstructionSize({0x12, 0x20, 0x0f, 0x00}, 0) == 2);
    CHECK(LiefCatalog::InstructionSize({0x12, 0x20, 0x0f, 0x00}, 2) == 2);
    CHECK(LiefCatalog::InstructionSize({0x12, 0x20}, 1) == 0);
    CHECK(LiefCatalog::InstructionSize({0x12}, 0) == 0);
    CHECK(LiefCatalog::InstructionSize({0x6e, 0x10, 0, 0}, 0) == 0);
    CHECK(LiefCatalog::InstructionSize({0x6e, 0x10, 0, 0, 0, 0}, 0) == 6);
    CHECK(LiefCatalog::InstructionSize({0x3e, 0}, 0) == 0);
    CHECK(LiefCatalog::InstructionSize({0, 1}, 0) == 0);
    CHECK(LiefCatalog::InstructionSize({0, 4, 0, 0}, 0) == 0);
    const std::vector<uint8_t> packed{0, 1, 1, 0, 7, 0, 0, 0, 4, 0, 0, 0};
    CHECK(LiefCatalog::InstructionSize(packed, 0) == packed.size());
    auto truncated = packed;
    truncated.resize(10);
    CHECK(LiefCatalog::InstructionSize(truncated, 0) == 0);
    std::vector<uint8_t> unaligned{0, 0};
    unaligned.insert(unaligned.end(), packed.begin(), packed.end());
    CHECK(LiefCatalog::InstructionSize(unaligned, 2) == 0);
    CHECK(LiefCatalog::InstructionSize({0, 2, 1, 0, 7, 0, 0, 0, 4, 0, 0, 0}, 0) == 12);
    // fill-array-data carries three bytes followed by its required padding.
    CHECK(LiefCatalog::InstructionSize({0, 3, 1, 0, 3, 0, 0, 0, 1, 2, 3, 0}, 0) == 12);
}

void RejectionChecks() {
    execapp::LiefCatalog catalog;
    std::string error;
    execapp::ReaderMethod method;
    method.source = "unchanged";
    CHECK(!catalog.FindMethod({"Ljava/lang/Object;", "toString", "()Ljava/lang/String;"}, &method, &error));
    CHECK(method.source == "unchanged");
    CHECK(error.find("class definition unavailable") != std::string::npos);
    execapp::SnapshotMethod reference;
    execapp::SnapshotField field;
    std::string string;
    CHECK(!catalog.MethodReference(0, 0, &reference, &error));
    CHECK(!catalog.FieldReference(0, 0, &field, &error));
    CHECK(!catalog.TypeReference(0, 0, &string, &error));
    CHECK(!catalog.StringReference(0, 0, &string, &error));
    execapp::DexImage invalid{"invalid.jar", "classes.dex", std::vector<uint8_t>(112)};
    bool contains = true;
    CHECK(!catalog.AddImage(invalid, "", &contains, &error));
    CHECK(!contains && catalog.retained_images() == 0 && catalog.retained_bytes() == 0);
    // An unsupported version is rejected before asking LIEF to parse tables.
    const std::vector<uint8_t> magic{'d', 'e', 'x', '\n', '0', '4', '1', 0};
    std::copy(magic.begin(), magic.end(), invalid.bytes.begin());
    CHECK(!catalog.AddImage(invalid, "", &contains, &error));
    CHECK(error.find("unsupported DEX version 41") != std::string::npos);
    invalid.bytes.resize(64u * 1024u * 1024u + 1u);
    CHECK(!catalog.AddImage(invalid, "", &contains, &error));
    CHECK(error.find("64-MiB") != std::string::npos);

    unsigned attempts = 0;
    catalog.SetClassLoader([&](const std::string& owner, std::string* nested_error) {
        ++attempts;
        execapp::ReaderMethod unused;
        return catalog.FindMethod({owner, "missing", "()V"}, &unused, nested_error);
    });
    CHECK(!catalog.FindMethod({"Ltest/Recursive;", "missing", "()V"}, &method, &error));
    CHECK(attempts == 1 && error.find("recursive class load") != std::string::npos);
}

void LocalFrameworkChecks(int argc, char** argv) {
    if (argc == 1) return;
    using execapp::LiefCatalog;
    const std::string application_info = "Landroid/content/pm/ApplicationInfo;";
    const execapp::SnapshotMethod writer{application_info, "writeToParcel", "(Landroid/os/Parcel;I)V"};
    auto first = LoadImage(argv[1], 1);
    LiefCatalog catalog;
    std::string error;
    bool contains = false;
    CHECK(catalog.AddImage(first, application_info, &contains, &error));
    CHECK(contains && catalog.retained_images() == 1);
    if (!contains) throw std::runtime_error(error);
    // This test now performs an exhaustive ordered scan. Re-adding a retained
    // image activates all its definitions without retaining it a second time.
    CHECK(catalog.AddImage(first, &error));
    CHECK(catalog.retained_images() == 1);
    size_t total_bytes = first.bytes.size();
    for (int i = 2; i < argc; ++i) {
        auto image = LoadImage(argv[i], static_cast<unsigned>(i));
        total_bytes += image.bytes.size();
        CHECK(catalog.AddImage(image, &error));
    }
    CHECK(catalog.retained_images() == static_cast<size_t>(argc - 1));
    CHECK(catalog.retained_bytes() == total_bytes);

    execapp::ReaderMethod method;
    CHECK(catalog.FindMethod(writer, &method, &error));
    CHECK(method.unit == 0 && !method.is_static && method.input_words == 3);
    CHECK(method.register_count >= method.input_words && !method.bytecode.empty());
    CHECK(method.source.find("local-framework.jar!/classes.dex#dex-sha1=") == 0);
    CHECK(method.source.size() == std::string("local-framework.jar!/classes.dex#dex-sha1=").size() + 40);

    bool saw_super_writer = false;
    std::unordered_set<std::string> fields;
    for (size_t offset = 0; offset < method.bytecode.size();) {
        const size_t length = LiefCatalog::InstructionSize(method.bytecode, offset);
        CHECK(length > 0);
        if (length == 0) break;
        const uint8_t opcode = method.bytecode[offset];
        if ((opcode >= 0x6e && opcode <= 0x72) || (opcode >= 0x74 && opcode <= 0x78)) {
            const uint32_t index = method.bytecode[offset + 2] | (uint32_t(method.bytecode[offset + 3]) << 8);
            execapp::SnapshotMethod reference;
            CHECK(catalog.MethodReference(method.unit, index, &reference, &error));
            CHECK(!reference.owner.empty() && !reference.name.empty() && !reference.descriptor.empty());
            if (opcode == 0x6f && reference.name == "writeToParcel") {
                saw_super_writer = reference.owner == "Landroid/content/pm/PackageItemInfo;" &&
                                   reference.descriptor == "(Landroid/os/Parcel;I)V";
            }
        }
        if (opcode >= 0x52 && opcode <= 0x6d) {
            const uint32_t index = method.bytecode[offset + 2] | (uint32_t(method.bytecode[offset + 3]) << 8);
            execapp::SnapshotField reference;
            CHECK(catalog.FieldReference(method.unit, index, &reference, &error));
            if (reference.owner == application_info) fields.insert(reference.name);
        }
        offset += length;
    }
    CHECK(saw_super_writer);
    CHECK(fields.count("overrideRes") && fields.count("overrideDensity") && fields.count("isNtFontsSupported"));
    CHECK(catalog.FindMethod({application_info, "<init>", "(Landroid/os/Parcel;)V"}, &method, &error));
    CHECK(method.input_words == 2 && !method.is_static);
    CHECK(catalog.FindMethod({application_info, "setVersionCode", "(J)V"}, &method, &error));
    CHECK(method.input_words == 3 && !method.is_static);
    CHECK(catalog.FindMethod({"Landroid/content/res/Configuration;", "needNewResources", "(II)Z"}, &method, &error));
    CHECK(method.input_words == 2 && method.is_static);
    CHECK(!catalog.FindMethod({application_info, "hashCode", "()I"}, &method, &error));
    CHECK(!error.empty());

    execapp::SnapshotMethod reference;
    execapp::SnapshotField field;
    std::string string;
    CHECK(catalog.TypeReference(0, 0, &string, &error) && !string.empty());
    CHECK(catalog.StringReference(0, 0, &string, &error));
    CHECK(!catalog.MethodReference(0, UINT32_MAX, &reference, &error));
    CHECK(!catalog.FieldReference(UINT32_MAX, 0, &field, &error));
    CHECK(!catalog.TypeReference(0, UINT32_MAX, &string, &error));
    CHECK(!catalog.StringReference(0, UINT32_MAX, &string, &error));

    if (argc >= 3) {
        // The second DEX references ApplicationInfo but does not define it.
        LiefCatalog discarded;
        auto second = LoadImage(argv[2], 2);
        contains = true;
        CHECK(discarded.AddImage(second, application_info, &contains, &error));
        CHECK(!contains && discarded.retained_images() == 0 && discarded.retained_bytes() == 0);
    }
    {
        LiefCatalog lazy;
        unsigned loads = 0;
        lazy.SetClassLoader([&](const std::string& owner, std::string* load_error) {
            ++loads;
            bool found = false;
            return lazy.AddImage(first, owner, &found, load_error) && found;
        });
        CHECK(lazy.FindMethod(writer, &method, &error));
        CHECK(lazy.FindMethod(writer, &method, &error));
        CHECK(loads == 1 && lazy.retained_images() == 1);
        CHECK(lazy.FindMethod({"Landroid/content/res/Configuration;", "needNewResources", "(II)Z"}, &method, &error));
        CHECK(loads == 2 && lazy.retained_images() == 1);
        CHECK(lazy.retained_bytes() == first.bytes.size());
        auto changed = first;
        changed.bytes.back() ^= 1;
        CHECK(!lazy.AddImage(changed, application_info, &contains, &error));
        CHECK(error.find("content changed") != std::string::npos);
        CHECK(lazy.retained_bytes() == first.bytes.size());
    }
    {
        auto malformed = first;
        malformed.entry_name = "truncated.dex";
        malformed.bytes.resize(512);
        CHECK(!catalog.AddImage(malformed, &error));
        CHECK(catalog.retained_bytes() == total_bytes);
        // Test-only corruption of the standard DEX endian tag. Production
        // obtains this field from LIEF::DEX::Header, never from byte offsets.
        malformed = first;
        malformed.entry_name = "endian-corrupt.dex";
        malformed.bytes[0x28] = 0x12;
        malformed.bytes[0x29] = 0x34;
        malformed.bytes[0x2a] = 0x56;
        malformed.bytes[0x2b] = 0x78;
        CHECK(!catalog.AddImage(malformed, &error));
        CHECK(error.find("little-endian") != std::string::npos);
        CHECK(catalog.retained_bytes() == total_bytes);
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        InstructionChecks();
        RejectionChecks();
        LocalFrameworkChecks(argc, argv);
    } catch (const std::exception& exception) {
        ++failures;
        std::cerr << exception.what() << '\n';
    }
    std::cout << "LIEF catalog: " << checks << " checks, " << failures << " failures";
    if (argc == 1) std::cout << " (local framework checks not requested)";
    std::cout << '\n';
    return failures == 0 ? 0 : 1;
}
