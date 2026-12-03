#pragma once

#include "aidl_language.h"
#include "aidl_typenames.h"

#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace jl::tools::aidl {

class [[clang::trivial_abi]] LoadErrorCode final {
public:
    [[nodiscard]] static constexpr LoadErrorCode invalid_arguments() noexcept { return LoadErrorCode{Kind::invalid_arguments}; }
    [[nodiscard]] static constexpr LoadErrorCode invalid_options() noexcept { return LoadErrorCode{Kind::invalid_options}; }
    [[nodiscard]] static constexpr LoadErrorCode invalid_source() noexcept { return LoadErrorCode{Kind::invalid_source}; }
    friend constexpr bool operator==(LoadErrorCode, LoadErrorCode) noexcept = default;

private:
    enum class Kind { invalid_arguments, invalid_options, invalid_source };
    explicit constexpr LoadErrorCode(Kind value) noexcept : value_(value) {}
    Kind value_;
};

struct LoadError {
    LoadErrorCode code;
    std::string input;
    std::string message;
};

// Owns every resolved document and type. AST references remain valid until
// this schema is destroyed; moving the schema preserves their addresses.
// A moved-from schema may be destroyed or assigned, but not inspected.
class Schema final {
public:
    Schema(Schema&&) noexcept = default;
    Schema& operator=(Schema&&) noexcept = default;
    Schema(const Schema&) = delete;
    Schema& operator=(const Schema&) = delete;
    ~Schema() noexcept = default;

    [[nodiscard]] const android::aidl::AidlTypenames& types() const noexcept;
    [[nodiscard]] std::span<const AidlDocument* const> roots() const noexcept;

private:
    Schema(std::unique_ptr<android::aidl::AidlTypenames> types,
           std::vector<const AidlDocument*> roots) noexcept;
    friend std::expected<Schema, LoadError> load_schema(
        std::span<const std::string>, std::span<const std::string>) noexcept;

    std::unique_ptr<android::aidl::AidlTypenames> types_;
    std::vector<const AidlDocument*> roots_;
};

// Uses AOSP's Java-language validation because framework AIDL can refer to
// opaque Java Parcelables. This loads and validates declarations; it neither
// generates Java nor claims opaque Parcelables contain a declared field schema.
// Include roots and every transitive input must be declared by the build action.
// Every discovered source document is resolved and validated, including imports
// that are not directly used by a requested root. roots() still lists only the
// caller's inputs in their original order.
// AOSP emits detailed source diagnostics to stderr. Ordinary option/source
// failures return expected; unexpected dependency exceptions remain fatal.
[[nodiscard]] std::expected<Schema, LoadError> load_schema(
    std::span<const std::string> input_files,
    std::span<const std::string> include_roots) noexcept;

} // namespace jl::tools::aidl
