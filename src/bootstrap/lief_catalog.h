#pragma once

#include "bootstrap/framework_snapshot_types.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace execapp {

struct ReaderMethod {
    SnapshotMethod key;
    // Unit IDs are stable, zero-based IDs of retained DEX images.
    uint32_t unit = 0;
    uint32_t register_count = 0;
    // Includes the receiver for instance methods; long/double use two words.
    uint32_t input_words = 0;
    bool is_static = false;
    std::vector<uint8_t> bytecode;
    // Archive path, entry name and the DEX header's declared SHA-1 signature.
    std::string source;
};

// Owns LIEF objects only before exec. The interface has no JNI dependency and
// exposes only the bounded metadata needed by the reader-program compiler.
class LiefCatalog {
public:
    using ClassLoader = std::function<bool(const std::string& owner, std::string* error)>;

    LiefCatalog();
    ~LiefCatalog();
    LiefCatalog(const LiefCatalog&) = delete;
    LiefCatalog& operator=(const LiefCatalog&) = delete;

    // A nonempty required_class retains the image only if it defines that
    // exact L...; class, and activates only that class for method lookup.
    // External references do not count. Empty activates all definitions, for
    // callers visiting every image in boot-class-path order. Re-adding the same
    // path/entry reuses the retained image after checking that its bytes match.
    // Success with *contains=false means a valid image was intentionally skipped.
    bool AddImage(const DexImage& image, const std::string& required_class,
                  bool* contains, std::string* error);
    bool AddImage(const DexImage& image, std::string* error);

    void SetClassLoader(ClassLoader loader);
    // Looks up an exact declared method, without guessing superclass overrides.
    // The loader is invoked only when the owning class definition is missing.
    bool FindMethod(const SnapshotMethod& key, ReaderMethod* result, std::string* error);
    bool MethodReference(uint32_t unit, uint32_t index,
                         SnapshotMethod* result, std::string* error) const;
    bool FieldReference(uint32_t unit, uint32_t index,
                        SnapshotField* result, std::string* error) const;
    bool TypeReference(uint32_t unit, uint32_t index,
                       std::string* result, std::string* error) const;
    bool StringReference(uint32_t unit, uint32_t index,
                         std::string* result, std::string* error) const;

    // Returns an instruction/payload size in bytes, or zero for a malformed,
    // truncated, unaligned or unsupported instruction. Sizes come from LIEF.
    static size_t InstructionSize(const std::vector<uint8_t>& bytecode, size_t byte_offset);

    size_t retained_images() const;
    size_t retained_bytes() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace execapp
