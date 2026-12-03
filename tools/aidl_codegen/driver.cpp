#include "tools/aidl_codegen/driver.hpp"
#include "tools/aidl_codegen/normalize.hpp"
#include "tools/aidl_frontend/frontend.hpp"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/Support/SHA256.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace codegen = tools::aidl::codegen;

std::optional<std::string> content_hash(const std::string& path) noexcept {
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    std::ostringstream bytes;
    bytes << input.rdbuf();
    if (input.bad() || bytes.bad()) return {};
    const auto value = bytes.str();
    const auto hash = llvm::SHA256::hash(llvm::ArrayRef{
        reinterpret_cast<const std::uint8_t*>(value.data()), value.size()});
    constexpr std::string_view digits = "0123456789abcdef";
    std::string result;
    result.reserve(hash.size() * 2);
    for (const auto byte : hash) { result.push_back(digits[byte >> 4]); result.push_back(digits[byte & 15]); }
    return result;
}

bool write_output(const std::string& path, const std::string& value) noexcept {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(value.data(), static_cast<std::streamsize>(value.size()));
    output.close();
    if (output) return true;
    std::fprintf(stderr, "aidl_codegen: cannot write %s\n", path.c_str());
    return false;
}

bool remap_type(codegen::TypeUse& use, const codegen::Model& destination) noexcept {
    if (use.builtin == codegen::BuiltinKind::defined) {
        const auto found = std::ranges::find(destination.declarations, use.canonical_name,
                                            &codegen::Declaration::canonical_name);
        if (found == destination.declarations.end()) return false;
        use.declaration = static_cast<std::size_t>(found - destination.declarations.begin());
    }
    for (auto& argument : use.arguments) if (!remap_type(argument, destination)) return false;
    return true;
}

std::expected<codegen::Model, std::string> load_model(
    const std::vector<std::string>& inputs, const std::vector<std::string>& includes,
    codegen::SourceSet sources) noexcept {
    const auto schema = tools::aidl::load_schema(inputs, includes);
    if (!schema) return std::unexpected(schema.error().input + ": " + schema.error().message);
    for (const auto& document : schema->types().AllDocuments()) {
        const auto path = document->GetLocation().GetFile();
        const auto digest = content_hash(path);
        if (!digest) return std::unexpected("Cannot hash declared source " + path);
        sources.inputs.push_back({path, *digest});
    }
    std::ranges::sort(sources.inputs, {}, &codegen::SourceInput::path);
    auto model = codegen::normalize(*schema, std::move(sources));
    if (!model) return std::unexpected(model.error().declaration + ": " + model.error().message);
    return std::move(*model);
}

} // namespace

int tools::aidl::codegen::detail::run(int argc, char** argv, Emit emit) noexcept {
    codegen::EmitOptions options;
    codegen::SourceSet sources;
    codegen::SourceSet semantic_sources;
    std::vector<std::string> inputs;
    std::vector<std::string> includes;
    std::vector<std::string> semantic_inputs;
    std::vector<std::string> semantic_includes;
    std::vector<std::string> sized_semantic_records;
    std::vector<std::string> semantic_evidence;
    std::map<std::string, std::string> expected_java;
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> expected_fields;
    std::map<std::string, codegen::SemanticRecordProjection::Entry> readers;
    std::map<std::string, codegen::SemanticRecordProjection::Entry> writers;
    std::string c_path;
    std::string cpp_path;
    std::string llvm_path;
    bool parsing_options = true;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument{argv[index]};
        if (parsing_options && argument == "--") { parsing_options = false; continue; }
        if (!parsing_options || !argument.starts_with('-')) { inputs.emplace_back(argument); continue; }
        if (argument == "--allow-external-codecs") { options.allow_external_codecs = true; continue; }
        if (argument.starts_with("-I") && argument.size() > 2) { includes.emplace_back(argument.substr(2)); continue; }
        if (++index == argc) {
            std::fprintf(stderr, "aidl_codegen: option %.*s needs a value\n", static_cast<int>(argument.size()), argument.data());
            return 2;
        }
        const std::string value{argv[index]};
        if (argument == "-I") includes.push_back(value);
        else if (argument == "--unit") options.unit = value;
        else if (argument == "--header-include") options.c_header = value;
        else if (argument == "--c-header") c_path = value;
        else if (argument == "--cpp-header") cpp_path = value;
        else if (argument == "--llvm-header") llvm_path = value;
        else if (argument == "--platform") sources.platform = value;
        else if (argument == "--revision") sources.revision = value;
        else if (argument == "--frontend-revision") sources.frontend_revision = value;
        else if (argument == "--semantic-schema") semantic_inputs.push_back(value);
        else if (argument == "--semantic-include") semantic_includes.push_back(value);
        else if (argument == "--semantic-revision") semantic_sources.revision = value;
        else if (argument == "--semantic-platform") semantic_sources.platform = value;
        else if (argument == "--semantic-evidence") semantic_evidence.push_back(value);
        else if (argument == "--sized-semantic-record") sized_semantic_records.push_back(value);
        else if (argument == "--semantic-reader" || argument == "--semantic-writer") {
            const auto first = value.find(':');
            const auto second = first == std::string::npos ? first : value.find(':', first + 1);
            auto& entries = argument == "--semantic-reader" ? readers : writers;
            if (first == std::string::npos || second == std::string::npos || first == 0 ||
                second == first + 1 || second + 1 == value.size() ||
                !entries.emplace(value.substr(0, first), codegen::SemanticRecordProjection::Entry{
                    value.substr(first + 1, second - first - 1), value.substr(second + 1)}).second) {
                std::fputs("aidl_codegen: invalid or duplicate semantic entry identity\n", stderr);
                return 2;
            }
        }
        else if (argument == "--semantic-expect-java") {
            const auto separator = value.find(':');
            if (separator == std::string::npos || separator == 0 || separator + 1 == value.size() ||
                !expected_java.emplace(value.substr(0, separator), value.substr(separator + 1)).second) {
                std::fputs("aidl_codegen: invalid or duplicate semantic Java identity\n", stderr);
                return 2;
            }
        } else if (argument == "--semantic-expect-field") {
            const auto separator = value.find(':');
            const auto member = separator == std::string::npos ? std::string::npos : value.rfind('.', separator);
            if (separator == std::string::npos || member == std::string::npos || member == 0 ||
                member + 1 == separator || separator + 1 == value.size()) {
                std::fputs("aidl_codegen: invalid semantic field identity\n", stderr);
                return 2;
            }
            expected_fields[value.substr(0, member)].emplace_back(
                value.substr(member + 1, separator - member - 1), value.substr(separator + 1));
        }
        else {
            std::fprintf(stderr, "aidl_codegen: unknown option %.*s\n", static_cast<int>(argument.size()), argument.data());
            return 2;
        }
    }
    if (c_path.empty() || cpp_path.empty() || llvm_path.empty() || options.unit.empty() ||
        inputs.empty() || sources.revision.empty() || sources.frontend_revision.empty()) {
        std::fputs("usage: generate --unit NAME --c-header OUTPUT.h --cpp-header OUTPUT.hpp "
                   "--llvm-header OUTPUT_llvm.hpp --revision REV --frontend-revision REV "
                   "[-I ROOT ...] [--semantic-schema INPUT.aidl ...] -- INPUT.aidl ...\n", stderr);
        return 2;
    }
    if (options.c_header.empty()) options.c_header = c_path.substr(c_path.find_last_of('/') + 1);
    auto model = load_model(inputs, includes, std::move(sources));
    if (!model) { std::fprintf(stderr, "aidl_codegen: %s\n", model.error().c_str()); return 1; }
    if (!semantic_inputs.empty()) {
        if (semantic_sources.revision.empty()) {
            std::fputs("aidl_codegen: semantic schemas need an explicit semantic revision\n", stderr);
            return 2;
        }
        semantic_sources.frontend_revision = model->sources.frontend_revision;
        for (const auto& path : semantic_evidence) {
            const auto digest = content_hash(path);
            if (!digest) { std::fprintf(stderr, "aidl_codegen: cannot hash semantic evidence %s\n", path.c_str()); return 1; }
            semantic_sources.inputs.push_back({path, *digest});
        }
        const auto semantic = load_model(semantic_inputs, semantic_includes, std::move(semantic_sources));
        if (!semantic) { std::fprintf(stderr, "aidl_codegen: %s\n", semantic.error().c_str()); return 1; }
        for (const auto root : semantic->roots) {
            if (root >= semantic->declarations.size()) return 1;
            const auto& declaration = semantic->declarations[root];
            if (declaration.kind != codegen::DeclarationKind::record) {
                std::fprintf(stderr, "aidl_codegen: semantic schema %s must be a structured record\n", declaration.canonical_name.c_str());
                return 1;
            }
            codegen::SemanticRecordProjection projection{
                declaration.canonical_name, declaration.java_class_descriptor,
                declaration.fields, semantic->sources,
                std::ranges::find(sized_semantic_records, declaration.canonical_name) != sized_semantic_records.end()};
            if (!readers.empty()) {
                const auto reader = readers.find(declaration.canonical_name);
                if (reader == readers.end()) {
                    std::fputs("aidl_codegen: unresolved semantic reader identity\n", stderr);
                    return 1;
                }
                projection.reader = reader->second;
            }
            if (!writers.empty()) {
                const auto writer = writers.find(declaration.canonical_name);
                if (writer == writers.end()) {
                    std::fputs("aidl_codegen: unresolved semantic writer identity\n", stderr);
                    return 1;
                }
                projection.writer = writer->second;
            }
            if (!expected_java.empty() || !expected_fields.empty()) {
                const auto identity = expected_java.find(declaration.canonical_name);
                const auto fields = expected_fields.find(declaration.canonical_name);
                if (identity == expected_java.end() || identity->second != declaration.java_class_descriptor ||
                    fields == expected_fields.end() || fields->second.size() != declaration.fields.size()) {
                    std::fprintf(stderr, "aidl_codegen: semantic projection identity/field count disagrees with its manifest: %s\n",
                                 declaration.canonical_name.c_str());
                    return 1;
                }
                for (std::size_t index = 0; index < declaration.fields.size(); ++index) {
                    const auto& field = declaration.fields[index];
                    if (fields->second[index].first != field.name ||
                        fields->second[index].second != field.type.java_descriptor) {
                        std::fprintf(stderr, "aidl_codegen: semantic projection field disagrees with its manifest: %s.%s\n",
                                     declaration.canonical_name.c_str(), field.name.c_str());
                        return 1;
                    }
                }
            }
            for (auto& field : projection.fields) {
                if (!remap_type(field.type, *model)) {
                    std::fprintf(stderr, "aidl_codegen: semantic field %s.%s refers to an undeclared API type\n",
                                 declaration.canonical_name.c_str(), field.name.c_str());
                    return 1;
                }
            }
            options.semantic_records.push_back(std::move(projection));
        }
        if ((!readers.empty() && readers.size() != options.semantic_records.size()) ||
            (!writers.empty() && writers.size() != options.semantic_records.size()) ||
            (!expected_java.empty() && expected_java.size() != options.semantic_records.size()) ||
            (!expected_fields.empty() && expected_fields.size() != options.semantic_records.size())) {
            std::fputs("aidl_codegen: manifest contains unresolved semantic record requirements\n", stderr);
            return 1;
        }
    } else if (!expected_java.empty() || !expected_fields.empty() || !readers.empty() || !writers.empty()) {
        std::fputs("aidl_codegen: semantic identity requirements need semantic source inputs\n", stderr);
        return 2;
    }
    const auto result = emit(*model, options);
    if (!result) {
        std::fprintf(stderr, "aidl_codegen: %s.%s: %s\n", result.error().declaration.c_str(),
                     result.error().member.c_str(), result.error().message.c_str());
        return 1;
    }
    if (!write_output(c_path, result->c_header) || !write_output(cpp_path, result->cpp_header) ||
        !write_output(llvm_path, result->llvm_header)) return 1;
    std::printf("schema=%s\n", result->schema_id.c_str());
    return 0;
}
