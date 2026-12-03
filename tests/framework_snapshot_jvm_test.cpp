#include "backend/android17/os/bootstrap/framework/framework_snapshot.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace backend::android17::os::detail;

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    JavaVM* vm = nullptr;
    JNIEnv* env = nullptr;
    JavaVMOption options[2]{};
    std::string checked = "-Xcheck:jni";
    std::string classpath = "-Djava.boot.class.path=/first.jar:/second.jar:/first.jar";
    options[0].optionString = checked.data();
    options[1].optionString = classpath.data();
    JavaVMInitArgs args{};
    args.version = JNI_VERSION_1_8;
    args.nOptions = 2;
    args.options = options;
    if (JNI_CreateJavaVM(&vm, reinterpret_cast<void**>(&env), &args) != JNI_OK) return 3;
    int checks = 0;
    int status = 0;
    std::string error;
    auto expect = [&](bool condition, const std::string& operation) {
        ++checks;
        if (!condition) throw std::runtime_error(operation + ": " + error);
        if (env->ExceptionCheck()) throw std::runtime_error(operation + ": left a Java exception pending");
    };
    try {
        FrameworkSnapshot snapshot(env);
        BootClasspath boot;
        expect(snapshot.DiscoverBootClasspath(&boot, &error), "discover property");
        expect(boot.entries == std::vector<std::string>{"/first.jar", "/second.jar"}, "ordered classpath deduplication");
        expect(boot.source == "java.boot.class.path", "classpath provenance");

        SnapshotObjectId text = 0, copy = 0, list = 0;
        expect(snapshot.CreateDefaultObject("Ljava/lang/String;", &text, &error), "public default constructor");
        expect(snapshot.CreateCopyObject(text, &copy, &error), "public exact copy constructor");
        expect(text != copy && text && copy, "independent copy identity");
        std::string descriptor;
        expect(snapshot.ObjectDescriptor(copy, &descriptor, &error), "copy descriptor");
        expect(descriptor == "Ljava/lang/String;", "exact runtime descriptor");
        expect(snapshot.CreateDefaultObject("Ljava/util/ArrayList;", &list, &error), "ArrayList constructor");
        SnapshotObjectId failed = 17;
        expect(!snapshot.CreateCopyObject(list, &failed, &error), "reject unavailable exact copy constructor");
        expect(failed == 0, "failed copy does not publish a handle");
        expect(!snapshot.CreateDefaultObject("Ljava/lang/Boolean;", &failed, &error), "reject unavailable public default constructor");

        backend::common::os::detail::SnapshotMethod actual;
        expect(snapshot.ResolveVirtualMethod(text, {"Ljava/lang/CharSequence;", "length", "()I"}, &actual, &error), "interface override resolution");
        expect(actual.owner == "Ljava/lang/String;" && actual.descriptor == "()I", "concrete override owner");
        expect(snapshot.ResolveVirtualMethod(list, {"Ljava/util/Collection;", "stream", "()Ljava/util/stream/Stream;"}, &actual, &error), "inherited interface default resolution");
        expect(actual.owner == "Ljava/util/Collection;", "interface default declaring owner");
        expect(snapshot.ResolveVirtualMethod(text, {"Ljava/lang/String;", "substring", "(II)Ljava/lang/String;"}, &actual, &error), "primitive parameters");
        expect(snapshot.ResolveVirtualMethod(text, {"Ljava/lang/String;", "getChars", "(II[CI)V"}, &actual, &error), "primitive array parameter");
        expect(snapshot.ResolveVirtualMethod(text, {"Ljava/lang/String;", "compareTo", "(Ljava/lang/String;)I"}, &actual, &error), "object parameter");
        expect(!snapshot.ResolveVirtualMethod(text, {"Ljava/lang/String;", "valueOf", "(I)Ljava/lang/String;"}, &actual, &error), "static virtual-method rejection");
        expect(!snapshot.ResolveVirtualMethod(text, {"Ljava/lang/String;", "getChars", "([V)V"}, &actual, &error), "invalid void array rejection");

        SnapshotValue value;
        expect(snapshot.ReadField({"Ljava/lang/Integer;", "MAX_VALUE", "I", true}, 0, &value, &error), "static primitive field");
        expect(value.kind == SnapshotValue::Kind::Int32 && value.bits == 2147483647, "int value bits");
        expect(snapshot.ReadField({"Ljava/lang/Long;", "MIN_VALUE", "J", true}, 0, &value, &error), "static long field");
        expect(value.kind == SnapshotValue::Kind::Int64 && value.bits == (uint64_t{1} << 63), "long value bits");
        expect(snapshot.ReadField({"Ljava/lang/Boolean;", "TRUE", "Ljava/lang/Boolean;", true}, 0, &value, &error), "exact object reference");
        expect(value.kind == SnapshotValue::Kind::Object && value.object != 0 && value.runtime_descriptor == "Ljava/lang/Boolean;", "retained concrete object descriptor");
        expect(!snapshot.ReadField({"Ljava/lang/Integer;", "doesNotExist", "I", true}, 0, &value, &error), "missing field fails with cleared exception");
        expect(snapshot.ReadStaticPrimitive({"Ljava/lang/System;", "currentTimeMillis", "()J"}, &value, &error), "no-argument primitive invocation");
        expect(value.kind == SnapshotValue::Kind::Int64 && value.bits > 0, "primitive invocation output");
        expect(!snapshot.ReadStaticPrimitive({"Ljava/lang/Integer;", "parseInt", "(Ljava/lang/String;)I"}, &value, &error), "reject nonconstant arguments");

        SnapshotMetadata metadata;
        expect(snapshot.ReadClassMetadata(text, {"Ljava/lang/Object;", "getClass", "()Ljava/lang/Class;"},
                                          &metadata, &error), "public Object.getClass metadata");
        expect(metadata.value.kind == SnapshotValue::Kind::Object && metadata.value.object != 0 &&
               metadata.value.runtime_descriptor == "Ljava/lang/Class;" &&
               metadata.dependency == "class=Ljava/lang/String;", "retained Class and stable descriptor");
        const auto string_class = metadata.value.object;
        expect(snapshot.ReadClassMetadata(string_class, {"Ljava/lang/Class;", "isPrimitive", "()Z"},
                                          &metadata, &error), "Class.isPrimitive without private fields");
        expect(metadata.value.bits == 0 && metadata.dependency == "class=Ljava/lang/String; result=0",
               "reference Class reports a stable false primitive query");
        expect(snapshot.ReadClassMetadata(string_class, {"Ljava/lang/Class;", "getName", "()Ljava/lang/String;"},
                                          &metadata, &error), "Class.getName through public API");
        expect(metadata.value.object != 0 && metadata.value.runtime_descriptor == "Ljava/lang/String;" &&
               metadata.dependency == "class=Ljava/lang/String; name=java.lang.String", "Class name retained and compared by value");
        expect(snapshot.ReadClassMetadata(string_class, {"Ljava/lang/Class;", "getClassLoader", "()Ljava/lang/ClassLoader;"},
                                          &metadata, &error), "Class.getClassLoader through public API");
        expect(metadata.value.kind == SnapshotValue::Kind::Object && metadata.value.object == 0 &&
               metadata.dependency == "class=Ljava/lang/String; loader=null", "bootstrap Class loader is represented as null");
        expect(!snapshot.ReadClassMetadata(text, {"Ljava/lang/Class;", "isPrimitive", "()Z"}, &metadata, &error),
               "reject non-Class metadata receiver");
        expect(!snapshot.ReadClassMetadata(0, {"Ljava/lang/Object;", "getClass", "()Ljava/lang/Class;"}, &metadata, &error),
               "reject null Object.getClass receiver");
        expect(!snapshot.ReadClassMetadata(string_class, {"Ljava/lang/Class;", "newInstance", "()Ljava/lang/Object;"}, &metadata, &error),
               "Class metadata cannot instantiate arbitrary Java objects");
        expect(!snapshot.ReadClassMetadata(text, {"Ljava/lang/String;", "isEmpty", "()Z"}, &metadata, &error),
               "metadata callback is not a general-purpose Java evaluator");

        const backend::common::os::detail::SnapshotMethod literal_context{"Ljava/lang/String;", "unused", "()V"};
        for (const std::string literal : {"I", "V", "[I", "Ljava/lang/String;"}) {
            expect(snapshot.ResolveClassLiteral(literal_context, literal, &metadata, &error), "resolve exact Class literal " + literal);
            expect(metadata.value.object != 0 && metadata.value.runtime_descriptor == "Ljava/lang/Class;" &&
                   metadata.dependency == "class=" + literal, "Class literal descriptor remains exact");
            const auto literal_class = metadata.value.object;
            expect(snapshot.ReadClassMetadata(literal_class, {"Ljava/lang/Class;", "isPrimitive", "()Z"}, &metadata, &error),
                   "primitive Class literal query");
            expect(metadata.value.bits == (literal == "I" || literal == "V"), "primitive query matches actual Java Class");
            expect(snapshot.ReadClassMetadata(literal_class, {"Ljava/lang/Class;", "isArray", "()Z"}, &metadata, &error),
                   "array Class literal query");
            expect(metadata.value.bits == (literal == "[I"), "array query matches actual Java Class");
        }
        expect(!snapshot.ResolveClassLiteral(literal_context, "[V", &metadata, &error), "reject malformed void array Class literal");
        expect(!snapshot.ResolveClassLiteral(literal_context, "Lmissing/NoSuchClass;", &metadata, &error),
               "missing Class literal clears the Java exception");
        expect(snapshot.ReadField({"Ljava/lang/Integer;", "TYPE", "Ljava/lang/Class;", true}, 0, &value, &error),
               "capture standard primitive TYPE field");
        expect(snapshot.ReadClassMetadata(value.object, {"Ljava/lang/Class;", "isPrimitive", "()Z"}, &metadata, &error) &&
               metadata.value.bits == 1, "Class queries also accept an actual retained Class field");

        const std::string root = argv[1];
        std::vector<std::string> entries;
        expect(snapshot.VisitDexEntries(root + "/order.jar", [&](const backend::common::os::detail::DexImage& image, std::string*) {
            entries.push_back(image.entry_name);
            expect(image.source_path == root + "/order.jar", "archive provenance");
            const unsigned char fill = image.entry_name == "classes.dex" ? 'A' : image.entry_name == "classes2.dex" ? 'B' : 'C';
            expect(image.bytes.size() == 200000 && std::all_of(image.bytes.begin(), image.bytes.end(), [fill](uint8_t byte) { return byte == fill; }), "streaming complete decompressed bytes");
            return DexVisitResult::Continue;
        }, &error), "multidex streaming");
        expect(entries == std::vector<std::string>{"classes.dex", "classes2.dex", "classes10.dex"}, "numeric order and ignored non-root/nonstandard entries");
        int visited = 0;
        expect(snapshot.VisitDexEntries(root + "/order.jar", [&](const backend::common::os::detail::DexImage&, std::string*) { ++visited; return DexVisitResult::Stop; }, &error), "visitor early stop");
        expect(visited == 1, "stop prevents further entry reads");
        expect(!snapshot.VisitDexEntries(root + "/order.jar", [](const backend::common::os::detail::DexImage&, std::string* output) { *output = "visitor failure"; return DexVisitResult::Error; }, &error), "visitor error propagation");
        expect(error == "visitor failure", "visitor error preserved through closing");
        expect(!snapshot.VisitDexEntries(root + "/duplicates.jar", [](const backend::common::os::detail::DexImage&, std::string*) { return DexVisitResult::Continue; }, &error), "duplicate multidex entry rejection");
        expect(error.find("duplicate") != std::string::npos, "duplicate diagnostic");
        expect(!snapshot.VisitDexEntries(root + "/oversize.jar", [](const backend::common::os::detail::DexImage&, std::string*) { return DexVisitResult::Continue; }, &error), "reject declared oversized decompression");
        expect(error.find("oversized") != std::string::npos, "oversize diagnostic");
        expect(!snapshot.VisitDexEntries(root + "/missing.jar", [](const backend::common::os::detail::DexImage&, std::string*) { return DexVisitResult::Continue; }, &error), "missing archive fails with cleared exception");
        expect(snapshot.ObjectDescriptor(text, &descriptor, &error), "snapshot remains usable after Java failures");
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        status = 1;
    }
    vm->DestroyJavaVM();
    if (!status) std::cout << "Framework snapshot JNI: " << checks << " checks passed\n";
    return status;
}
