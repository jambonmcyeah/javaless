#include "android17_rect_bindings_llvm.hpp"
#include "backend/android17/os/bootstrap/native/codec_compiler.hpp"
#include "backend/android17/os/bootstrap/parcel/codec_dex_binding.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

// Host-only fixture producer. The input DEX files are extracted from one pinned
// framework archive by the caller after its manifest/hash validation. Production
// DexCatalog verifies them again; field order comes from their actual methods.
int main(int argc, char** argv) noexcept {
    namespace codec = backend::android17::os::detail;
    namespace generated = backend::android17::os::generated::nandroid17_5frect;
    constexpr std::string_view owner = "Landroid/graphics/Rect;";
    if (argc < 3) {
        std::fprintf(stderr, "usage: build_rect_codec_fixture OUTPUT_ARTIFACT VERIFIED_DEX...\n");
        return 2;
    }
    codec::DexCatalog catalog;
    bool found = false;
    for (int index = 2; index < argc; ++index) {
        std::ifstream input(argv[index], std::ios::binary);
        if (!input) { std::fprintf(stderr, "Cannot read DEX fixture %s\n", argv[index]); return 1; }
        codec::DexImage image{argv[index], std::filesystem::path(argv[index]).filename().string(), {}};
        image.bytes.assign(std::istreambuf_iterator<char>(input), {});
        const auto added = catalog.add_image(image, owner);
        if (!added) { std::fprintf(stderr, "%s\n", added.error().c_str()); return 1; }
        found |= *added;
    }
    if (!found) { std::fprintf(stderr, "Verified fixture contains no Android Rect definition\n"); return 1; }
    const auto type = std::ranges::find(generated::schema.types, owner, &codec::CodecTypeBinding::java_descriptor);
    if (type == generated::schema.types.end()) return 1;
    const auto type_id = static_cast<std::uint32_t>(type - generated::schema.types.begin());
    std::array<codec::CodecRecordPlan, 2> plans;
    for (std::size_t index = 0; index < plans.size(); ++index) {
        const bool read = index == 0;
        const codec::SnapshotMethod method{std::string{owner}, read ? "readFromParcel" : "writeToParcel",
            read ? "(Landroid/os/Parcel;)V" : "(Landroid/os/Parcel;I)V"};
        auto plan = codec::bind_codec_record(generated::schema, type_id,
            read ? codec::CodecOperationRole::read_value : codec::CodecOperationRole::write_value, method, catalog);
        if (!plan) { std::fprintf(stderr, "%s\n", plan.error().message.c_str()); return 1; }
        for (const auto& source : plan->source_identities)
            std::printf("Rect %s: %s\n", method.name.c_str(), source.c_str());
        plans[index] = std::move(*plan);
    }
    auto artifact = codec::compile_native_codecs(generated::schema, plans);
    if (!artifact) { std::fprintf(stderr, "%s: %s\n", artifact.error().operation.c_str(), artifact.error().message.c_str()); return 1; }
    auto encoded = codec::encode_codec_artifact(*artifact);
    if (!encoded) { std::fprintf(stderr, "%s\n", encoded.error().message.c_str()); return 1; }
    std::ofstream output(argv[1], std::ios::binary);
    output.write(reinterpret_cast<const char*>(encoded->data()), static_cast<std::streamsize>(encoded->size()));
    output.close();
    if (!output) { std::fprintf(stderr, "Cannot write generated Rect fixture\n"); return 1; }
    std::printf("Generated %zu-byte Rect ELF, schema %s\n", artifact->image.size(), artifact->schema_id.c_str());
    return 0;
}
