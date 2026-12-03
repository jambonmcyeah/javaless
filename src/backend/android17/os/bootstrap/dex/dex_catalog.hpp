#pragma once

#include "backend/android17/os/bootstrap/framework/framework_snapshot_types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace backend::android17::os::detail {

struct ReaderExceptionHandler {
    // DEX program counters count 16-bit code units, not bytes.
    std::uint32_t target_dex_pc = 0;
    // An absent descriptor denotes a catch-all handler.
    std::optional<std::string> type_descriptor;
};

struct ReaderTryRegion {
    std::uint32_t start_dex_pc = 0;
    std::uint32_t code_unit_count = 0;
    std::vector<ReaderExceptionHandler> handlers;
};

struct ReaderMethod {
    SnapshotMethod key;
    // Stable zero-based ID of a verified DEX unit. A DEX041 image may contain
    // several units that share one retained byte buffer.
    std::uint32_t unit = 0;
    std::uint32_t register_count = 0;
    // Includes the receiver for instance methods; long/double use two words.
    std::uint32_t input_words = 0;
    bool is_static = false;
    std::vector<std::uint8_t> bytecode;
    // Archive path, entry name and the DEX header's declared SHA-1 signature.
    // Container units additionally identify their verified header offset.
    std::string source;
    // Production methods always provide this AOSP CodeItem metadata. Synthetic
    // semantic compiler fixtures can explicitly leave the outgoing count unset.
    std::optional<std::uint32_t> output_words;
    std::vector<ReaderTryRegion> try_regions;
};

// Bootstrap-only catalog. AOSP verifies every retained DEX before this class
// uses its table, class, code-item, or exception accessors. Returned values own
// their strings and bytecode; no borrowed DexFile pointer escapes the catalog.
// Malformed input and unavailable data return expected errors. Unexpected
// allocation, dependency, or loader exceptions terminate at this noexcept
// boundary; continuing after such a failure is not a supported catalog state.
class DexCatalog {
public:
    template <typename Value>
    using Result = std::expected<Value, std::string>;
    using ClassLoader = std::function<Result<void>(std::string_view owner)>;

    DexCatalog() noexcept;
    ~DexCatalog() noexcept;
    DexCatalog(const DexCatalog&) = delete;
    DexCatalog& operator=(const DexCatalog&) = delete;

    // A requested class activates only that definition, preserving lazy
    // boot-path shadowing. An empty descriptor activates all definitions in
    // image/container order. Existing definitions always retain precedence.
    // false means a valid image without the requested definition was skipped.
    // Re-adding a path/entry compares its exact bytes and reuses the image.
    [[nodiscard]] Result<bool> add_image(const DexImage& image,
                                         std::string_view required_class = {}) noexcept;

    void set_class_loader(ClassLoader loader) noexcept;
    // The loader runs only when an exact owning class definition is absent.
    [[nodiscard]] Result<ReaderMethod> find_method(const SnapshotMethod& key) noexcept;
    [[nodiscard]] Result<SnapshotMethod> method_reference(std::uint32_t unit,
                                                         std::uint32_t index) const noexcept;
    [[nodiscard]] Result<SnapshotField> field_reference(std::uint32_t unit,
                                                       std::uint32_t index) const noexcept;
    [[nodiscard]] Result<std::string> type_reference(std::uint32_t unit,
                                                    std::uint32_t index) const noexcept;
    [[nodiscard]] Result<std::string> string_reference(std::uint32_t unit,
                                                      std::uint32_t index) const noexcept;

    [[nodiscard]] std::size_t retained_images() const noexcept;
    [[nodiscard]] std::size_t retained_units() const noexcept;
    [[nodiscard]] std::size_t retained_bytes() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace backend::android17::os::detail
