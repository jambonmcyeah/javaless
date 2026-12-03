#pragma once

#include <javaless/core/build.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace jl::core {

struct BundleEntry;

// An owned data snapshot, not a native object or lazy Parcel view. No compiler
// registers, field tracing, object handles, or decode limits are public here.
struct BundleData {
    std::vector<BundleEntry> entries;
    bool has_intent = false;

    BundleData() noexcept;
    BundleData(const BundleData&) noexcept;
    BundleData& operator=(const BundleData&) noexcept;
    BundleData(BundleData&&) noexcept;
    BundleData& operator=(BundleData&&) noexcept;
    ~BundleData() noexcept;
};

using BundleStringArray = std::vector<std::optional<std::string>>;
using BundleValue = std::variant<std::monostate, std::string, std::int32_t,
    std::int64_t, float, double, bool, BundleData, std::vector<std::int32_t>,
    BundleStringArray>;

struct BundleEntry {
    // Java ArrayMap permits a null key. Strings are UTF-8 values obtained from
    // the selected backend's Java String16 conversion, not retained wire bytes.
    std::optional<std::string> key;
    BundleValue value;
};

// Define these after BundleEntry is complete. Ordinary allocation failures in
// copying a snapshot are unrecoverable, consistent with other SDK value copies.
inline BundleData::BundleData() noexcept = default;
inline BundleData::BundleData(const BundleData&) noexcept = default;
inline BundleData& BundleData::operator=(const BundleData&) noexcept = default;
inline BundleData::BundleData(BundleData&&) noexcept = default;
inline BundleData& BundleData::operator=(BundleData&&) noexcept = default;
inline BundleData::~BundleData() noexcept = default;

} // namespace jl::core
