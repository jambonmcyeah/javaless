#include "tools/aidl_frontend/frontend.hpp"

#include "aidl.h"
#include "io_delegate.h"
#include "logging.h"
#include "options.h"

#include <algorithm>
#include <exception>
#include <limits>
#include <mutex>
#include <set>
#include <utility>

namespace jl::tools::aidl {
namespace {

// The selected upstream frontend uses process-global getopt and diagnostic
// state. Serialize loads rather than presenting those operations as reentrant.
std::mutex loading_mutex;

[[nodiscard]] bool valid_path(const std::string& path) noexcept {
    return !path.empty() && path.find('\0') == std::string::npos;
}

} // namespace

Schema::Schema(std::unique_ptr<android::aidl::AidlTypenames> types,
               std::vector<const AidlDocument*> roots) noexcept
    : types_(std::move(types)), roots_(std::move(roots)) {}

const android::aidl::AidlTypenames& Schema::types() const noexcept {
    if (!types_) std::terminate();
    return *types_;
}

std::span<const AidlDocument* const> Schema::roots() const noexcept {
    if (!types_) std::terminate();
    return roots_;
}

std::expected<Schema, LoadError> load_schema(
    std::span<const std::string> input_files,
    std::span<const std::string> include_roots) noexcept {
    constexpr auto maximum_arguments = static_cast<std::size_t>(std::numeric_limits<int>::max()) - 7;
    if (input_files.empty() || input_files.size() > maximum_arguments ||
        include_roots.size() > maximum_arguments - input_files.size()) {
        return std::unexpected(LoadError{LoadErrorCode::invalid_arguments(), {},
            "Provide at least one AIDL input and a representable argument count"});
    }
    for (const auto& input : input_files) {
        if (!valid_path(input)) {
            return std::unexpected(LoadError{LoadErrorCode::invalid_arguments(), input,
                "An AIDL input path must be nonempty and contain no NUL"});
        }
    }
    for (const auto& include : include_roots) {
        if (!valid_path(include)) {
            return std::unexpected(LoadError{LoadErrorCode::invalid_arguments(), include,
                "An AIDL include root must be nonempty and contain no NUL"});
        }
    }

    // Output options satisfy the upstream inspection task's argument grammar;
    // no output routine is linked or called by this selected frontend.
    std::vector<std::string> arguments{
        "jl-aidl-frontend", "--lang=java", "--dumpapi", "--out=.", "--omit_invocation"};
    for (const auto& include : include_roots) arguments.push_back("-I" + include);
    arguments.emplace_back("--");
    arguments.insert(arguments.end(), input_files.begin(), input_files.end());
    std::vector<const char*> argv;
    argv.reserve(arguments.size() + 1);
    for (const auto& argument : arguments) argv.push_back(argument.c_str());
    argv.push_back(nullptr);

    const std::lock_guard lock{loading_mutex};
    AidlErrorLog::clearError();
    AidlNode::ClearUnvisitedNodes();
    const android::aidl::Options options{static_cast<int>(arguments.size()), argv.data(),
                                         android::aidl::Options::Language::JAVA};
    if (!options.Ok()) {
        return std::unexpected(LoadError{LoadErrorCode::invalid_options(), {}, options.GetErrorMessage()});
    }

    auto types = std::make_unique<android::aidl::AidlTypenames>();
    const android::aidl::IoDelegate io;
    std::set<std::string> validated_inputs;
    const auto validate = [&](const std::string& input) noexcept -> std::expected<void, LoadError> {
        if (!validated_inputs.insert(android::aidl::IoDelegate::CleanPath(input)).second) return {};
        if (android::aidl::internals::load_and_validate_aidl(input, options, io, types.get(), nullptr) !=
            android::aidl::AidlError::OK) {
            return std::unexpected(LoadError{LoadErrorCode::invalid_source(), input,
                "AOSP AIDL validation failed; see the source diagnostics"});
        }
        return {};
    };
    for (const auto& input : input_files) {
        auto result = validate(input);
        if (!result) return std::unexpected(std::move(result.error()));
    }
    // Upstream loads imported documents but only resolves and validates the
    // selected input's full contents. A model of the complete import closure
    // must also validate unused nested declarations, defaults and union tags.
    // Validation can discover further imports, so inspect the growing list.
    for (std::size_t index = 0; index < types->AllDocuments().size(); ++index) {
        const auto& document = types->AllDocuments()[index];
        if (document->IsPreprocessed()) continue;
        const auto input = document->GetLocation().GetFile();
        auto result = validate(input);
        if (!result) return std::unexpected(std::move(result.error()));
    }

    std::vector<const AidlDocument*> roots;
    roots.reserve(input_files.size());
    for (const auto& input : input_files) {
        const auto clean = android::aidl::IoDelegate::CleanPath(input);
        const auto found = std::ranges::find_if(types->AllDocuments(), [&](const auto& document) noexcept {
            return document->GetLocation().GetFile() == clean;
        });
        // A successful upstream load must retain its input document.
        if (found == types->AllDocuments().end()) std::terminate();
        roots.push_back(found->get());
    }
    return Schema{std::move(types), std::move(roots)};
}

} // namespace jl::tools::aidl
