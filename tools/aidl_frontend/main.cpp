#include "tools/aidl_frontend/frontend.hpp"

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

int main(int argc, char** argv) noexcept {
    std::vector<std::string> includes;
    std::vector<std::string> inputs;
    bool options = true;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument{argv[index]};
        if (options && argument == "--") {
            options = false;
        } else if (options && argument == "-I") {
            if (++index == argc) {
                std::fputs("schema_inspect: -I requires an include directory\n", stderr);
                return 2;
            }
            includes.emplace_back(argv[index]);
        } else if (options && argument.starts_with("-I") && argument.size() > 2) {
            includes.emplace_back(argument.substr(2));
        } else if (options && argument.starts_with('-')) {
            std::fputs("usage: schema_inspect -I INCLUDE_ROOT [ -I ROOT ... ] -- INPUT.aidl ...\n", stderr);
            return 2;
        } else {
            inputs.emplace_back(argument);
        }
    }

    const auto schema = jl::tools::aidl::load_schema(inputs, includes);
    if (!schema) {
        std::fprintf(stderr, "schema_inspect: %s: %s\n",
                     schema.error().input.c_str(), schema.error().message.c_str());
        return 1;
    }
    std::printf("documents=%zu roots=%zu\n", schema->types().AllDocuments().size(), schema->roots().size());
    for (const auto* document : schema->roots()) {
        std::printf("input=%s\n", document->GetLocation().GetFile().c_str());
        for (const auto& type : document->DefinedTypes()) {
            std::printf("type=%s fields=%zu methods=%zu nested=%zu\n",
                        type->GetCanonicalName().c_str(), type->GetFields().size(),
                        type->GetMethods().size(), type->GetNestedTypes().size());
            for (const auto& method : type->GetMethods()) {
                if (method->IsUserDefined()) {
                    std::printf("method=%s id=%d oneway=%s\n", method->GetName().c_str(),
                                method->GetId(), method->IsOneway() ? "true" : "false");
                }
            }
        }
    }
    return 0;
}
