#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace backend::common::os::detail {

// Owned, version-independent DEX source and member identities. The catalog
// verifies image bytes before exposing code or reference tables to analysis.
struct DexImage {
    std::string source_path;
    std::string entry_name;
    std::vector<std::uint8_t> bytes;
};

struct SnapshotField {
    std::string owner;
    std::string name;
    std::string descriptor;
    bool is_static = false;
};

struct SnapshotMethod {
    std::string owner;
    std::string name;
    std::string descriptor;
};

} // namespace backend::common::os::detail
