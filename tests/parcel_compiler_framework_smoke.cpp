#include "bootstrap/lief_catalog.h"
#include "bootstrap/parcel_compiler.h"
#ifdef EXECAPP_TEST_NATIVE_AOT
#include "bootstrap/parcel_native_compiler.h"
#endif

#include <fstream>
#include <iostream>
#include <iterator>
#include <map>

// Optional source-inspection check. Inputs are DEX entries extracted from a
// framework supplied by the developer, never a checked-in proprietary JAR.
// The resolver deliberately models disabled feature gates. This proves that
// real installed bytecode can be extracted; it is NOT an Android writer oracle.
int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: parcel_compiler_framework_smoke classes.dex [classes2.dex ...]\n";
        return 2;
    }
    execapp::LiefCatalog catalog;
    std::string error;
    for (int i = 1; i < argc; ++i) {
        std::ifstream file(argv[i], std::ios::binary);
        if (!file) { std::cerr << "cannot read " << argv[i] << '\n'; return 1; }
        execapp::DexImage image{argv[i], "classes.dex", {}};
        image.bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        if (!catalog.AddImage(image, &error)) { std::cerr << error << '\n'; return 1; }
    }
    std::map<std::string, execapp::SnapshotObjectId> object_ids;
    std::map<execapp::SnapshotObjectId, std::string> descriptors;
    descriptors[1] = "Landroid/content/pm/ApplicationInfo;";
    descriptors[2] = "Landroid/content/res/Configuration;";
    execapp::ParcelCompileResolver resolver;
    resolver.read_field = [&](const execapp::SnapshotField& field, execapp::SnapshotObjectId receiver,
                              execapp::SnapshotValue* value, std::string* why) {
        *value = {};
        if (field.descriptor.empty()) { *why = "empty fixture field type"; return false; }
        if (field.descriptor.front() != 'L' && field.descriptor.front() != '[') {
            if (!field.is_static) {
                *why = "extractor tried to freeze an instance primitive: " + field.owner + "->" + field.name;
                return false;
            }
            value->kind = field.descriptor == "J" ? execapp::SnapshotValue::Kind::Int64
                                                  : execapp::SnapshotValue::Kind::Int32;
            value->bits = 0;
            return true;
        }
        value->kind = execapp::SnapshotValue::Kind::Object;
        value->runtime_descriptor = field.descriptor;
        const std::string key = std::to_string(receiver) + field.owner + "->" + field.name;
        auto found = object_ids.find(key);
        if (found == object_ids.end())
            found = object_ids.emplace(key, static_cast<uint32_t>(100 + object_ids.size())).first;
        value->object = found->second;
        descriptors[value->object] = value->runtime_descriptor;
        return true;
    };
    resolver.read_static = [](const execapp::SnapshotMethod& method, execapp::SnapshotValue*, std::string* why) {
        *why = "fixture cannot execute framework method " + method.owner + "->" + method.name;
        return false;
    };
    resolver.resolve_virtual = [&](execapp::SnapshotObjectId receiver, const execapp::SnapshotMethod& method,
                                   execapp::SnapshotMethod* resolved, std::string* why) {
        const auto found = descriptors.find(receiver);
        if (found == descriptors.end() || found->second != method.owner) {
            *why = "fixture cannot prove concrete dispatch for " + method.owner + "->" + method.name;
            return false;
        }
        *resolved = method;
        return true;
    };
    std::cout << "Host source inspection only; synthetic static gates are disabled.\n";
    const execapp::SnapshotMethod roots[] = {
        {"Landroid/content/pm/ApplicationInfo;", "<init>", "(Landroid/os/Parcel;)V"},
        {"Landroid/content/res/Configuration;", "readFromParcel", "(Landroid/os/Parcel;)V"},
    };
    for (uint32_t i = 0; i < 2; ++i) {
        execapp::CompiledParcelReader result;
        if (!execapp::CompileParcelReader(catalog, resolver, roots[i], i + 1, &result, &error)) {
            std::cerr << roots[i].owner << ": " << error << '\n';
            return 1;
        }
        std::cout << roots[i].owner << " instructions=" << result.program.instructions.size()
                  << " registers=" << result.program.register_count << '\n';
#ifdef EXECAPP_TEST_NATIVE_AOT
        execapp::NativeParcelProgram native;
        if (!execapp::CompileNativeParcel(result.program, &native, &error)) {
            std::cerr << "native compilation: " << error << '\n';
            return 1;
        }
        execapp::MappedNativeParcelProgram mapped;
        if (!mapped.Load(native, &error)) { std::cerr << error << '\n'; return 1; }
        std::cout << "  native_bytes=" << native.code.size() << " mapped=rx\n";
#endif
        for (const auto& instruction : result.program.instructions) {
            if (!instruction.field.empty()) std::cout << "  " << instruction.field << '\n';
        }
    }
    return 0;
}
