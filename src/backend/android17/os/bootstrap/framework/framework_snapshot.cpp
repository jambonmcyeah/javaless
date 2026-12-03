#include "backend/android17/os/bootstrap/framework/framework_snapshot.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <set>
#include <utility>

namespace backend::android17::os::detail {
namespace {

constexpr std::size_t kMaxObjects = 1024;
constexpr std::size_t kMaxClasspathBytes = 64 * 1024;
constexpr std::size_t kMaxClasspathEntries = 512;
constexpr std::size_t kMaxDexBytes = 64 * 1024 * 1024;
constexpr std::size_t kMaxArchiveDexBytes = 256 * 1024 * 1024;
constexpr std::size_t kMaxDexEntries = 256;
constexpr std::size_t kMaxSampleBytes = 4 * 1024 * 1024;
constexpr jsize kReadChunkBytes = 64 * 1024;

bool Fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

bool Check(JNIEnv* env, const std::string& operation, std::string* error) {
    if (!env->ExceptionCheck()) return true;
    env->ExceptionClear();
    return Fail(error, operation + " raised a Java exception; no access exemption was applied");
}

template <typename T>
bool Require(JNIEnv* env, T value, const std::string& operation, std::string* error) {
    if (!Check(env, operation, error)) return false;
    return value != nullptr || Fail(error, operation + " returned null");
}

class LocalFrame {
public:
    explicit LocalFrame(JNIEnv* env) : env_(env), active_(env->PushLocalFrame(48) == JNI_OK) {}
    ~LocalFrame() { if (active_) env_->PopLocalFrame(nullptr); }
    bool valid(std::string* error) const {
        return Check(env_, "allocating bootstrap local references", error) &&
               (active_ || Fail(error, "could not allocate bootstrap local references"));
    }
private:
    JNIEnv* env_;
    bool active_;
};

// Also closes on early error paths. A cleanup exception must not replace the
// concrete error already reported by the failed operation.
class ScopedClose {
public:
    ScopedClose(JNIEnv* env, jobject object, jmethodID close)
        : env_(env), object_(object), close_(close) {}
    ~ScopedClose() {
        if (!closed_) {
            env_->CallVoidMethod(object_, close_);
            if (env_->ExceptionCheck()) env_->ExceptionClear();
        }
    }
    bool Close(const char* description, std::string* error) {
        closed_ = true;
        env_->CallVoidMethod(object_, close_);
        return Check(env_, description, error);
    }
private:
    JNIEnv* env_;
    jobject object_;
    jmethodID close_;
    bool closed_ = false;
};

bool StringBytes(JNIEnv* env, jstring value, std::string* result, std::size_t limit,
                 const char* description, std::string* error) {
    result->clear();
    if (!value) return true;
    const jsize length = env->GetStringUTFLength(value);
    if (!Check(env, description, error)) return false;
    if (length < 0 || static_cast<std::size_t>(length) > limit)
        return Fail(error, std::string(description) + " exceeds the bootstrap bound");
    const char* bytes = env->GetStringUTFChars(value, nullptr);
    if (!Require(env, bytes, description, error)) return false;
    try {
        result->assign(bytes, static_cast<std::size_t>(length));
    } catch (...) {
        env->ReleaseStringUTFChars(value, bytes);
        throw;
    }
    env->ReleaseStringUTFChars(value, bytes);
    return Check(env, description, error);
}

bool OwnerName(const std::string& descriptor, std::string* result, std::string* error) {
    if (descriptor.size() < 3 || descriptor.size() > 4096 || descriptor.front() != 'L' ||
        descriptor.back() != ';' || descriptor.find('\0') != std::string::npos)
        return Fail(error, "invalid field/method owner descriptor");
    *result = descriptor.substr(1, descriptor.size() - 2);
    if (result->find_first_of(".;[") != std::string::npos)
        return Fail(error, "owner must be a full DEX class descriptor");
    return true;
}

bool MemberName(const std::string& name, std::string* error) {
    return (!name.empty() && name.size() <= 4096 &&
            name.find_first_of(".;[/<>") == std::string::npos &&
            name.find('\0') == std::string::npos) || Fail(error, "invalid requested member name");
}

bool FieldType(const std::string& descriptor, char* kind, std::string* error) {
    if (descriptor.empty() || descriptor.size() > 4096 ||
        descriptor.find('\0') != std::string::npos)
        return Fail(error, "invalid field descriptor");
    *kind = descriptor.front();
    if (descriptor.size() == 1 && std::string("ZBCSIJFD").find(*kind) != std::string::npos)
        return true;
    if (*kind == 'L') {
        std::string unused;
        return OwnerName(descriptor, &unused, error);
    }
    if (*kind == '[') {
        const std::size_t dimensions = descriptor.find_first_not_of('[');
        if (dimensions == std::string::npos || dimensions > 255)
            return Fail(error, "invalid array field descriptor");
        char element = 0;
        return FieldType(descriptor.substr(dimensions), &element, error);
    }
    return Fail(error, "unsupported field descriptor " + descriptor);
}

bool MethodTypes(const std::string& descriptor, std::vector<std::string>* parameters,
                 std::string* return_type, std::string* error) {
    parameters->clear();
    if (descriptor.size() < 3 || descriptor.size() > 4096 || descriptor.front() != '(' ||
        descriptor.find('\0') != std::string::npos)
        return Fail(error, "invalid requested method descriptor");
    std::size_t position = 1;
    while (position < descriptor.size() && descriptor[position] != ')') {
        const std::size_t start = position;
        while (position < descriptor.size() && descriptor[position] == '[') ++position;
        if (position == descriptor.size()) return Fail(error, "incomplete method parameter type");
        if (descriptor[position] == 'L') {
            position = descriptor.find(';', position);
            if (position == std::string::npos) return Fail(error, "incomplete method object type");
        }
        ++position;
        const std::string parameter = descriptor.substr(start, position - start);
        char unused = 0;
        if (!FieldType(parameter, &unused, error)) return false;
        parameters->push_back(parameter);
        if (parameters->size() > 255) return Fail(error, "method parameter bound exceeded");
    }
    if (position >= descriptor.size() || descriptor[position] != ')')
        return Fail(error, "method descriptor has no closing parenthesis");
    *return_type = descriptor.substr(position + 1);
    char unused = 0;
    return *return_type == "V" || FieldType(*return_type, &unused, error);
}

bool ClassDescriptor(JNIEnv* env, jclass type, std::string* result, std::string* error) {
    jclass class_class = env->FindClass("java/lang/Class");
    if (!Require(env, class_class, "finding public Class", error)) return false;
    jmethodID get_name = env->GetMethodID(class_class, "getName", "()Ljava/lang/String;");
    if (!Require(env, get_name, "resolving Class.getName", error)) return false;
    auto name = static_cast<jstring>(env->CallObjectMethod(type, get_name));
    if (!Require(env, name, "reading reflected class name", error)) return false;
    if (!StringBytes(env, name, result, 4096, "reflected class name", error)) return false;
    if (result->empty()) return Fail(error, "empty reflected class name");
    const std::pair<const char*, const char*> primitives[] = {
        {"boolean", "Z"}, {"byte", "B"}, {"char", "C"}, {"short", "S"}, {"int", "I"},
        {"long", "J"}, {"float", "F"}, {"double", "D"}, {"void", "V"},
    };
    for (const auto& primitive : primitives) {
        if (*result == primitive.first) {
            *result = primitive.second;
            return true;
        }
    }
    std::replace(result->begin(), result->end(), '.', '/');
    if (result->front() != '[') *result = "L" + *result + ";";
    return true;
}

bool ClassForDescriptor(JNIEnv* env, const std::string& descriptor, jobject loader,
                        jclass* result, std::string* error) {
    char type = 0;
    if (descriptor == "V") type = 'V';
    else if (!FieldType(descriptor, &type, error)) return false;
    const char* wrapper = nullptr;
    switch (type) {
        case 'Z': wrapper = "java/lang/Boolean"; break;
        case 'B': wrapper = "java/lang/Byte"; break;
        case 'C': wrapper = "java/lang/Character"; break;
        case 'S': wrapper = "java/lang/Short"; break;
        case 'I': wrapper = "java/lang/Integer"; break;
        case 'J': wrapper = "java/lang/Long"; break;
        case 'F': wrapper = "java/lang/Float"; break;
        case 'D': wrapper = "java/lang/Double"; break;
        case 'V': wrapper = "java/lang/Void"; break;
        default: break;
    }
    if (wrapper) {
        jclass wrapper_class = env->FindClass(wrapper);
        if (!Require(env, wrapper_class, "finding primitive class wrapper", error)) return false;
        jfieldID primitive_type = env->GetStaticFieldID(wrapper_class, "TYPE", "Ljava/lang/Class;");
        if (!Require(env, primitive_type, "resolving primitive TYPE", error)) return false;
        *result = static_cast<jclass>(env->GetStaticObjectField(wrapper_class, primitive_type));
        env->DeleteLocalRef(wrapper_class);
        return Require(env, *result, "reading primitive TYPE", error);
    }
    std::string name = type == 'L' ? descriptor.substr(1, descriptor.size() - 2) : descriptor;
    std::replace(name.begin(), name.end(), '/', '.');
    jclass class_class = env->FindClass("java/lang/Class");
    if (!Require(env, class_class, "finding public Class", error)) return false;
    jmethodID for_name = env->GetStaticMethodID(class_class, "forName",
        "(Ljava/lang/String;ZLjava/lang/ClassLoader;)Ljava/lang/Class;");
    if (!Require(env, for_name, "resolving public Class.forName", error)) return false;
    jstring binary_name = env->NewStringUTF(name.c_str());
    if (!Require(env, binary_name, "creating method parameter class name", error)) return false;
    *result = static_cast<jclass>(env->CallStaticObjectMethod(class_class, for_name,
                                                            binary_name, JNI_FALSE, loader));
    env->DeleteLocalRef(binary_name);
    env->DeleteLocalRef(class_class);
    return Require(env, *result, "resolving referenced class " + descriptor, error);
}

bool ConstructPublicObject(JNIEnv* env, jclass type, jclass parameter_type, jobject argument,
                           jobject* result, std::string* error) {
    jclass class_class = env->FindClass("java/lang/Class");
    if (!Require(env, class_class, "finding public Class", error)) return false;
    jmethodID get_constructor = env->GetMethodID(class_class, "getConstructor",
        "([Ljava/lang/Class;)Ljava/lang/reflect/Constructor;");
    if (!Require(env, get_constructor, "resolving Class.getConstructor", error)) return false;
    const jsize count = parameter_type ? 1 : 0;
    jobjectArray types = env->NewObjectArray(count, class_class, parameter_type);
    if (!Require(env, types, "allocating exact constructor parameters", error)) return false;
    jobject constructor = env->CallObjectMethod(type, get_constructor, types);
    if (!Require(env, constructor, "resolving exact public validation constructor", error)) return false;
    jclass constructor_class = env->FindClass("java/lang/reflect/Constructor");
    if (!Require(env, constructor_class, "finding public Constructor", error)) return false;
    jmethodID new_instance = env->GetMethodID(constructor_class, "newInstance",
        "([Ljava/lang/Object;)Ljava/lang/Object;");
    if (!Require(env, new_instance, "resolving Constructor.newInstance", error)) return false;
    jclass object_class = env->FindClass("java/lang/Object");
    if (!Require(env, object_class, "finding public Object", error)) return false;
    jobjectArray arguments = env->NewObjectArray(count, object_class, argument);
    if (!Require(env, arguments, "allocating validation constructor arguments", error)) return false;
    *result = env->CallObjectMethod(constructor, new_instance, arguments);
    return Require(env, *result, "constructing independent validation object", error);
}

uint64_t FloatBits(jfloat value) {
    uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

uint64_t DoubleBits(jdouble value) {
    uint64_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// Android multidex discovery uses root classes.dex, classes2.dex, ... .
// Returning zero means the entry is not one of those names.
uint32_t DexEntryIndex(const std::string& name) {
    if (name == "classes.dex") return 1;
    if (name.size() <= 11 || name.compare(0, 7, "classes") != 0 ||
        name.compare(name.size() - 4, 4, ".dex") != 0) return 0;
    const std::string digits = name.substr(7, name.size() - 11);
    if (digits.empty() || digits.front() == '0') return 0;
    uint32_t index = 0;
    for (char ch : digits) {
        if (ch < '0' || ch > '9' || index > 100000) return 0;
        index = index * 10 + static_cast<uint32_t>(ch - '0');
    }
    return index >= 2 ? index : 0;
}

}  // namespace

FrameworkSnapshot::~FrameworkSnapshot() {
    if (env_) for (jobject object : objects_) env_->DeleteGlobalRef(object);
}

jobject FrameworkSnapshot::Lookup(SnapshotObjectId object) const {
    if (object == kNullSnapshotObject || object > objects_.size()) return nullptr;
    return objects_[object - 1];
}

bool FrameworkSnapshot::Retain(jobject object, SnapshotObjectId* result, std::string* error) {
    *result = kNullSnapshotObject;
    if (!object) return true;
    for (std::size_t i = 0; i < objects_.size(); ++i) {
        if (env_->IsSameObject(object, objects_[i])) {
            *result = static_cast<SnapshotObjectId>(i + 1);
            return true;
        }
    }
    if (objects_.size() >= kMaxObjects) return Fail(error, "bootstrap object reference limit reached");
    jobject retained = env_->NewGlobalRef(object);
    if (!Require(env_, retained, "retaining referenced framework object", error)) return false;
    try {
        objects_.push_back(retained);
    } catch (...) {
        env_->DeleteGlobalRef(retained);
        throw;
    }
    *result = static_cast<SnapshotObjectId>(objects_.size());
    return true;
}

bool FrameworkSnapshot::Initialize(jobject context, std::string* error) {
    if (!env_ || !context) return Fail(error, "framework snapshot requires a JNI Context");
    if (application_info_ || configuration_) return Fail(error, "framework snapshot already initialized");
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    jclass context_class = env_->FindClass("android/content/Context");
    if (!Require(env_, context_class, "finding public Context", error)) return false;
    if (!env_->IsInstanceOf(context, context_class)) return Fail(error, "bootstrap object is not a Context");
    jmethodID get_info = env_->GetMethodID(context_class, "getApplicationInfo",
                                         "()Landroid/content/pm/ApplicationInfo;");
    if (!Require(env_, get_info, "resolving Context.getApplicationInfo", error)) return false;
    jmethodID get_resources = env_->GetMethodID(context_class, "getResources",
                                              "()Landroid/content/res/Resources;");
    if (!Require(env_, get_resources, "resolving Context.getResources", error)) return false;
    DiscoveryStage info_stage(observer_, "read_actual_application_info");
    jobject info = env_->CallObjectMethod(context, get_info);
    if (!Require(env_, info, "reading actual ApplicationInfo", error)) return false;
    info_stage.Finish();
    DiscoveryStage resources_stage(observer_, "read_resources");
    jobject resources = env_->CallObjectMethod(context, get_resources);
    if (!Require(env_, resources, "reading actual Resources", error)) return false;
    resources_stage.Finish();
    jclass resources_class = env_->GetObjectClass(resources);
    if (!Require(env_, resources_class, "reading Resources class", error)) return false;
    jmethodID get_configuration = env_->GetMethodID(resources_class, "getConfiguration",
                                                   "()Landroid/content/res/Configuration;");
    if (!Require(env_, get_configuration, "resolving Resources.getConfiguration", error)) return false;
    DiscoveryStage configuration_stage(observer_, "read_actual_configuration");
    jobject configuration = env_->CallObjectMethod(resources, get_configuration);
    if (!Require(env_, configuration, "reading actual Configuration", error)) return false;
    configuration_stage.Finish();
    return Retain(info, &application_info_, error) && Retain(configuration, &configuration_, error);
}

bool FrameworkSnapshot::DiscoverBootClasspath(BootClasspath* result, std::string* error) {
    if (!env_ || !result) return Fail(error, "invalid boot classpath output");
    *result = {};
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    jclass system = env_->FindClass("java/lang/System");
    if (!Require(env_, system, "finding public System", error)) return false;
    jmethodID get_property = env_->GetStaticMethodID(system, "getProperty",
                                                    "(Ljava/lang/String;)Ljava/lang/String;");
    if (!Require(env_, get_property, "resolving System.getProperty", error)) return false;
    jstring key = env_->NewStringUTF("java.boot.class.path");
    if (!Require(env_, key, "creating boot classpath property name", error)) return false;
    auto value = static_cast<jstring>(env_->CallStaticObjectMethod(system, get_property, key));
    if (!Check(env_, "reading java.boot.class.path", error)) return false;
    std::string classpath;
    if (!StringBytes(env_, value, &classpath, kMaxClasspathBytes, "boot classpath", error)) return false;
    result->source = "java.boot.class.path";
    if (classpath.empty()) {
        const char* environment = std::getenv("BOOTCLASSPATH");
        if (!environment || !*environment) return Fail(error, "the effective boot classpath is unavailable");
        if (std::strlen(environment) > kMaxClasspathBytes)
            return Fail(error, "BOOTCLASSPATH exceeds the bootstrap bound");
        classpath = environment;
        result->source = "BOOTCLASSPATH";
    }
    std::set<std::string> seen;
    std::size_t start = 0;
    while (start <= classpath.size()) {
        const std::size_t end = classpath.find(':', start);
        const std::string entry = classpath.substr(start, end == std::string::npos ? end : end - start);
        if (!entry.empty()) {
            if (entry.front() != '/' || entry.find('\0') != std::string::npos)
                return Fail(error, "boot classpath contains a non-absolute entry");
            if (seen.insert(entry).second) result->entries.push_back(entry);
            if (result->entries.size() > kMaxClasspathEntries)
                return Fail(error, "boot classpath entry limit reached");
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return !result->entries.empty() || Fail(error, "boot classpath has no archive entries");
}

bool FrameworkSnapshot::Describe(jobject object, std::string* result, std::string* error) {
    result->clear();
    if (!object) return true;
    jclass runtime_class = env_->GetObjectClass(object);
    if (!Require(env_, runtime_class, "reading referenced object's concrete class", error)) return false;
    return ClassDescriptor(env_, runtime_class, result, error);
}

bool FrameworkSnapshot::ObjectDescriptor(SnapshotObjectId object, std::string* result,
                                         std::string* error) {
    if (!env_ || !result) return Fail(error, "invalid object descriptor output");
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    if (object && !Lookup(object)) return Fail(error, "unknown bootstrap object ID");
    return Describe(Lookup(object), result, error);
}

bool FrameworkSnapshot::CreateDefaultObject(const std::string& descriptor,
                                            SnapshotObjectId* result, std::string* error) {
    if (!env_ || !result) return Fail(error, "invalid default validation object output");
    *result = kNullSnapshotObject;
    std::string owner;
    if (!OwnerName(descriptor, &owner, error)) return false;
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    jclass type = env_->FindClass(owner.c_str());
    if (!Require(env_, type, "finding validation class " + descriptor, error)) return false;
    jobject instance = nullptr;
    return ConstructPublicObject(env_, type, nullptr, nullptr, &instance, error) &&
           Retain(instance, result, error);
}

bool FrameworkSnapshot::CreateCopyObject(SnapshotObjectId source, SnapshotObjectId* result,
                                         std::string* error) {
    if (!env_ || !result || !Lookup(source)) return Fail(error, "invalid copy validation object");
    *result = kNullSnapshotObject;
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    jobject original = Lookup(source);
    jclass type = env_->GetObjectClass(original);
    if (!Require(env_, type, "reading validation object's concrete class", error)) return false;
    jobject instance = nullptr;
    return ConstructPublicObject(env_, type, type, original, &instance, error) &&
           Retain(instance, result, error);
}

bool FrameworkSnapshot::ResolveVirtualMethod(SnapshotObjectId receiver,
                                             const backend::common::os::detail::SnapshotMethod& declared,
                                             backend::common::os::detail::SnapshotMethod* resolved, std::string* error) {
    if (!env_ || !resolved || !Lookup(receiver)) return Fail(error, "invalid virtual method receiver");
    std::string owner;
    std::vector<std::string> parameters;
    std::string return_type;
    if (!OwnerName(declared.owner, &owner, error) || !MemberName(declared.name, error) ||
        !MethodTypes(declared.descriptor, &parameters, &return_type, error)) return false;
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    jobject object = Lookup(receiver);
    jclass runtime_class = env_->GetObjectClass(object);
    if (!Require(env_, runtime_class, "reading virtual receiver class", error)) return false;
    jclass class_class = env_->FindClass("java/lang/Class");
    if (!Require(env_, class_class, "finding public Class", error)) return false;
    jmethodID get_loader = env_->GetMethodID(class_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
    if (!Require(env_, get_loader, "resolving Class.getClassLoader", error)) return false;
    jobject loader = env_->CallObjectMethod(runtime_class, get_loader);
    if (!Check(env_, "reading virtual receiver class loader", error)) return false;
    jclass declared_class = nullptr;
    if (!ClassForDescriptor(env_, declared.owner, loader, &declared_class, error)) return false;
    if (!env_->IsInstanceOf(object, declared_class))
        return Fail(error, "virtual receiver does not implement " + declared.owner);
    jmethodID get_method = env_->GetMethodID(class_class, "getMethod",
        "(Ljava/lang/String;[Ljava/lang/Class;)Ljava/lang/reflect/Method;");
    if (!Require(env_, get_method, "resolving Class.getMethod", error)) return false;
    jobjectArray types = env_->NewObjectArray(static_cast<jsize>(parameters.size()), class_class, nullptr);
    if (!Require(env_, types, "allocating exact virtual method parameter types", error)) return false;
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        jclass parameter = nullptr;
        if (!ClassForDescriptor(env_, parameters[i], loader, &parameter, error)) return false;
        env_->SetObjectArrayElement(types, static_cast<jsize>(i), parameter);
        env_->DeleteLocalRef(parameter);
        if (!Check(env_, "setting exact virtual method parameter type", error)) return false;
    }
    jstring name = env_->NewStringUTF(declared.name.c_str());
    if (!Require(env_, name, "creating virtual method name", error)) return false;
    jobject reflected = env_->CallObjectMethod(runtime_class, get_method, name, types);
    if (!Require(env_, reflected, "resolving exact public virtual method " + declared.name, error)) return false;
    jclass method_class = env_->FindClass("java/lang/reflect/Method");
    if (!Require(env_, method_class, "finding public Method", error)) return false;
    jmethodID get_modifiers = env_->GetMethodID(method_class, "getModifiers", "()I");
    if (!Require(env_, get_modifiers, "resolving Method.getModifiers", error)) return false;
    const jint modifiers = env_->CallIntMethod(reflected, get_modifiers);
    if (!Check(env_, "reading virtual method modifiers", error)) return false;
    if (modifiers & 0x0008) return Fail(error, "requested virtual method resolves to a static method");
    jmethodID get_declaring = env_->GetMethodID(method_class, "getDeclaringClass", "()Ljava/lang/Class;");
    if (!Require(env_, get_declaring, "resolving Method.getDeclaringClass", error)) return false;
    jmethodID get_return = env_->GetMethodID(method_class, "getReturnType", "()Ljava/lang/Class;");
    if (!Require(env_, get_return, "resolving Method.getReturnType", error)) return false;
    auto declaring_class = static_cast<jclass>(env_->CallObjectMethod(reflected, get_declaring));
    if (!Require(env_, declaring_class, "reading actual method declaring class", error)) return false;
    auto return_class = static_cast<jclass>(env_->CallObjectMethod(reflected, get_return));
    if (!Require(env_, return_class, "reading actual method return type", error)) return false;
    backend::common::os::detail::SnapshotMethod actual;
    actual.name = declared.name;
    if (!ClassDescriptor(env_, declaring_class, &actual.owner, error) ||
        !ClassDescriptor(env_, return_class, &return_type, error)) return false;
    actual.descriptor = "(";
    for (const auto& parameter : parameters) actual.descriptor += parameter;
    actual.descriptor += ")" + return_type;
    *resolved = std::move(actual);
    return true;
}

bool FrameworkSnapshot::ReadField(const backend::common::os::detail::SnapshotField& field, SnapshotObjectId receiver,
                                  SnapshotValue* result, std::string* error) {
    DiscoveryStage field_stage(observer_, "read_field", " member=" + DiscoveryField(field.owner + "." + field.name));
    if (!env_ || !result) return Fail(error, "invalid field snapshot output");
    std::string owner;
    char type = 0;
    if (!OwnerName(field.owner, &owner, error) || !MemberName(field.name, error) ||
        !FieldType(field.descriptor, &type, error)) return false;
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    jclass owner_class = env_->FindClass(owner.c_str());
    const std::string description = field.owner + "." + field.name + ":" + field.descriptor;
    if (!Require(env_, owner_class, "resolving field owner " + description, error)) return false;
    jobject object = Lookup(receiver);
    if (field.is_static ? receiver != kNullSnapshotObject : object == nullptr)
        return Fail(error, "invalid receiver for " + description);
    if (!field.is_static && !env_->IsInstanceOf(object, owner_class))
        return Fail(error, "receiver type mismatch for " + description);
    jfieldID id = field.is_static
        ? env_->GetStaticFieldID(owner_class, field.name.c_str(), field.descriptor.c_str())
        : env_->GetFieldID(owner_class, field.name.c_str(), field.descriptor.c_str());
    if (!Require(env_, id, "resolving referenced field " + description, error)) return false;
    SnapshotValue value;
#define READ_FIELD(Type) (field.is_static ? env_->GetStatic##Type##Field(owner_class, id) \
                                        : env_->Get##Type##Field(object, id))
    switch (type) {
        case 'Z': value.bits = READ_FIELD(Boolean) != JNI_FALSE; break;
        case 'B': value.bits = static_cast<uint64_t>(static_cast<int64_t>(READ_FIELD(Byte))); break;
        case 'C': value.bits = READ_FIELD(Char); break;
        case 'S': value.bits = static_cast<uint64_t>(static_cast<int64_t>(READ_FIELD(Short))); break;
        case 'I': value.bits = static_cast<uint64_t>(static_cast<int64_t>(READ_FIELD(Int))); break;
        case 'J': value.kind = SnapshotValue::Kind::Int64;
                  value.bits = static_cast<uint64_t>(READ_FIELD(Long)); break;
        case 'F': value.kind = SnapshotValue::Kind::Float32; value.bits = FloatBits(READ_FIELD(Float)); break;
        case 'D': value.kind = SnapshotValue::Kind::Float64; value.bits = DoubleBits(READ_FIELD(Double)); break;
        case 'L': case '[': {
            value.kind = SnapshotValue::Kind::Object;
            jobject referenced = READ_FIELD(Object);
            if (!Check(env_, "reading referenced field " + description, error)) return false;
            if (!Retain(referenced, &value.object, error) ||
                !Describe(referenced, &value.runtime_descriptor, error)) return false;
            break;
        }
        default: return Fail(error, "unsupported field kind");
    }
#undef READ_FIELD
    if (!Check(env_, "reading referenced field " + description, error)) return false;
    *result = std::move(value);
    return true;
}

bool FrameworkSnapshot::ResolveClassLiteral(const backend::common::os::detail::SnapshotMethod& context,
                                             const std::string& descriptor,
                                             SnapshotMetadata* result, std::string* error) {
    DiscoveryStage stage(observer_, "class_literal",
                         " owner=" + DiscoveryField(context.owner) +
                         " type=" + DiscoveryField(descriptor));
    if (!env_ || !result) return Fail(error, "invalid Class literal output");
    std::string owner;
    if (!OwnerName(context.owner, &owner, error)) return false;
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    jclass context_class = env_->FindClass(owner.c_str());
    if (!Require(env_, context_class, "resolving Class literal's defining class", error)) return false;
    jclass class_class = env_->FindClass("java/lang/Class");
    if (!Require(env_, class_class, "finding public Class", error)) return false;
    jmethodID get_loader = env_->GetMethodID(class_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
    if (!Require(env_, get_loader, "resolving Class.getClassLoader", error)) return false;
    jobject loader = env_->CallObjectMethod(context_class, get_loader);
    if (!Check(env_, "reading Class literal's defining loader", error)) return false;
    jclass resolved = nullptr;
    if (!ClassForDescriptor(env_, descriptor, loader, &resolved, error)) return false;
    std::string actual;
    if (!ClassDescriptor(env_, resolved, &actual, error)) return false;
    if (actual != descriptor) return Fail(error, "Class literal descriptor changed during resolution");
    SnapshotMetadata metadata;
    metadata.value.kind = SnapshotValue::Kind::Object;
    metadata.value.runtime_descriptor = "Ljava/lang/Class;";
    if (!Retain(resolved, &metadata.value.object, error)) return false;
    metadata.dependency = "class=" + actual;
    *result = std::move(metadata);
    return true;
}

bool FrameworkSnapshot::ReadClassMetadata(SnapshotObjectId receiver,
                                          const backend::common::os::detail::SnapshotMethod& method,
                                          SnapshotMetadata* result, std::string* error) {
    const std::string member = method.owner + "->" + method.name + method.descriptor;
    DiscoveryStage stage(observer_, "class_metadata", " member=" + DiscoveryField(member));
    if (!env_ || !result || !Lookup(receiver))
        return Fail(error, "Class metadata requires a retained nonnull bootstrap receiver");
    const bool object_class = method.owner == "Ljava/lang/Object;" &&
        method.name == "getClass" && method.descriptor == "()Ljava/lang/Class;";
    const bool boolean_query = method.owner == "Ljava/lang/Class;" &&
        (method.name == "isPrimitive" || method.name == "isArray") && method.descriptor == "()Z";
    const bool name_query = method.owner == "Ljava/lang/Class;" && method.name == "getName" &&
        method.descriptor == "()Ljava/lang/String;";
    const bool loader_query = method.owner == "Ljava/lang/Class;" && method.name == "getClassLoader" &&
        method.descriptor == "()Ljava/lang/ClassLoader;";
    if (!object_class && !boolean_query && !name_query && !loader_query)
        return Fail(error, "unsupported public Class metadata operation " + member);
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    jobject object = Lookup(receiver);
    jclass class_class = env_->FindClass("java/lang/Class");
    if (!Require(env_, class_class, "finding public Class", error)) return false;
    jclass represented = nullptr;
    if (object_class) {
        represented = env_->GetObjectClass(object);
        if (!Require(env_, represented, "reading Object.getClass metadata", error)) return false;
    } else {
        if (!env_->IsInstanceOf(object, class_class))
            return Fail(error, "Class metadata receiver is not java.lang.Class");
        represented = static_cast<jclass>(object);
    }
    std::string descriptor;
    if (!ClassDescriptor(env_, represented, &descriptor, error)) return false;
    SnapshotMetadata metadata;
    metadata.dependency = "class=" + descriptor;
    if (object_class) {
        metadata.value.kind = SnapshotValue::Kind::Object;
        metadata.value.runtime_descriptor = "Ljava/lang/Class;";
        if (!Retain(represented, &metadata.value.object, error)) return false;
    } else {
        jmethodID query = env_->GetMethodID(class_class, method.name.c_str(), method.descriptor.c_str());
        if (!Require(env_, query, "resolving public Class metadata " + member, error)) return false;
        if (boolean_query) {
            metadata.value.bits = env_->CallBooleanMethod(represented, query) != JNI_FALSE;
            if (!Check(env_, "reading public Class metadata " + member, error)) return false;
            metadata.dependency += " result=" + std::to_string(metadata.value.bits);
        } else {
            jobject value = env_->CallObjectMethod(represented, query);
            if (!Check(env_, "reading public Class metadata " + member, error)) return false;
            metadata.value.kind = SnapshotValue::Kind::Object;
            if (!Retain(value, &metadata.value.object, error) ||
                !Describe(value, &metadata.value.runtime_descriptor, error)) return false;
            if (name_query) {
                if (!value) return Fail(error, "Class.getName returned null");
                std::string name;
                if (!StringBytes(env_, static_cast<jstring>(value), &name, 4096,
                                 "public Class name", error)) return false;
                metadata.dependency += " name=" + name;
            } else {
                metadata.dependency += value ? " loader=" + metadata.value.runtime_descriptor
                                             : " loader=null";
            }
        }
    }
    *result = std::move(metadata);
    return true;
}

bool FrameworkSnapshot::ReadStaticPrimitive(const backend::common::os::detail::SnapshotMethod& method, SnapshotValue* result,
                                            std::string* error) {
    DiscoveryStage flag_stage(observer_, "read_static_flag", " member=" + DiscoveryField(method.owner + "." + method.name));
    if (!env_ || !result) return Fail(error, "invalid static flag output");
    std::string owner;
    if (!OwnerName(method.owner, &owner, error) || !MemberName(method.name, error)) return false;
    if (method.descriptor.size() != 3 || method.descriptor.compare(0, 2, "()") != 0 ||
        std::string("ZBCSIJFD").find(method.descriptor.back()) == std::string::npos)
        return Fail(error, "only no-arg primitive static flag methods are supported");
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    jclass owner_class = env_->FindClass(owner.c_str());
    const std::string description = method.owner + "." + method.name + method.descriptor;
    if (!Require(env_, owner_class, "resolving static flag class " + description, error)) return false;
    jmethodID id = env_->GetStaticMethodID(owner_class, method.name.c_str(), method.descriptor.c_str());
    if (!Require(env_, id, "resolving referenced static flag " + description, error)) return false;
    SnapshotValue value;
    switch (method.descriptor.back()) {
        case 'Z': value.bits = env_->CallStaticBooleanMethod(owner_class, id) != JNI_FALSE; break;
        case 'B': value.bits = static_cast<uint64_t>(static_cast<int64_t>(env_->CallStaticByteMethod(owner_class, id))); break;
        case 'C': value.bits = env_->CallStaticCharMethod(owner_class, id); break;
        case 'S': value.bits = static_cast<uint64_t>(static_cast<int64_t>(env_->CallStaticShortMethod(owner_class, id))); break;
        case 'I': value.bits = static_cast<uint64_t>(static_cast<int64_t>(env_->CallStaticIntMethod(owner_class, id))); break;
        case 'J': value.kind = SnapshotValue::Kind::Int64;
                  value.bits = static_cast<uint64_t>(env_->CallStaticLongMethod(owner_class, id)); break;
        case 'F': value.kind = SnapshotValue::Kind::Float32;
                  value.bits = FloatBits(env_->CallStaticFloatMethod(owner_class, id)); break;
        case 'D': value.kind = SnapshotValue::Kind::Float64;
                  value.bits = DoubleBits(env_->CallStaticDoubleMethod(owner_class, id)); break;
        default: return Fail(error, "unsupported static flag return type");
    }
    if (!Check(env_, "evaluating referenced static flag " + description, error)) return false;
    *result = std::move(value);
    return true;
}

bool FrameworkSnapshot::Serialize(SnapshotObjectId object, SerializedSample* result,
                                  std::string* error) {
    if (!env_ || !result || !Lookup(object)) return Fail(error, "invalid serialization snapshot object");
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    SerializedSample sample;
    jobject source = Lookup(object);
    if (!Describe(source, &sample.runtime_descriptor, error)) return false;
    jclass source_class = env_->GetObjectClass(source);
    if (!Require(env_, source_class, "reading serializer class", error)) return false;
    jmethodID writer = env_->GetMethodID(source_class, "writeToParcel", "(Landroid/os/Parcel;I)V");
    if (!Require(env_, writer, "resolving actual writeToParcel", error)) return false;
    jclass parcel_class = env_->FindClass("android/os/Parcel");
    if (!Require(env_, parcel_class, "finding public Parcel", error)) return false;
    jmethodID obtain = env_->GetStaticMethodID(parcel_class, "obtain", "()Landroid/os/Parcel;");
    if (!Require(env_, obtain, "resolving Parcel.obtain", error)) return false;
    jmethodID recycle = env_->GetMethodID(parcel_class, "recycle", "()V");
    if (!Require(env_, recycle, "resolving Parcel.recycle", error)) return false;
    jmethodID position = env_->GetMethodID(parcel_class, "dataPosition", "()I");
    if (!Require(env_, position, "resolving Parcel.dataPosition", error)) return false;
    jmethodID size = env_->GetMethodID(parcel_class, "dataSize", "()I");
    if (!Require(env_, size, "resolving Parcel.dataSize", error)) return false;
    jmethodID has_fds = env_->GetMethodID(parcel_class, "hasFileDescriptors", "()Z");
    if (!Require(env_, has_fds, "resolving Parcel.hasFileDescriptors", error)) return false;
    jmethodID marshall = env_->GetMethodID(parcel_class, "marshall", "()[B");
    if (!Require(env_, marshall, "resolving Parcel.marshall", error)) return false;
    jobject parcel = env_->CallStaticObjectMethod(parcel_class, obtain);
    if (!Require(env_, parcel, "obtaining serializer oracle Parcel", error)) return false;
    ScopedClose close(env_, parcel, recycle);
    env_->CallVoidMethod(source, writer, parcel, 0);
    if (!Check(env_, "calling actual " + sample.runtime_descriptor + ".writeToParcel", error)) return false;
    const jint end = env_->CallIntMethod(parcel, position);
    if (!Check(env_, "reading serializer oracle position", error)) return false;
    const jint bytes = env_->CallIntMethod(parcel, size);
    if (!Check(env_, "reading serializer oracle size", error)) return false;
    if (end != bytes || bytes < 0 || static_cast<std::size_t>(bytes) > kMaxSampleBytes)
        return Fail(error, "serializer oracle has an invalid, oversized, or incomplete byte range");
    const jboolean contains_fds = env_->CallBooleanMethod(parcel, has_fds);
    if (!Check(env_, "checking serializer oracle file descriptors", error)) return false;
    if (contains_fds) return Fail(error, "serializer oracle contains file descriptors");
    auto data = static_cast<jbyteArray>(env_->CallObjectMethod(parcel, marshall));
    if (!Require(env_, data, "marshalling Binder-free serializer oracle", error)) return false;
    if (env_->GetArrayLength(data) != bytes)
        return Fail(error, "serializer oracle size changed while marshalling");
    sample.bytes.resize(static_cast<std::size_t>(bytes));
    if (bytes) env_->GetByteArrayRegion(data, 0, bytes, reinterpret_cast<jbyte*>(sample.bytes.data()));
    if (!Check(env_, "copying serializer oracle bytes", error)) return false;
    sample.writer_end = end;
    if (!close.Close("recycling serializer oracle Parcel", error)) return false;
    *result = std::move(sample);
    return true;
}

bool FrameworkSnapshot::VisitDexEntries(const std::string& archive_path, const DexVisitor& visitor,
                                       std::string* error, std::string_view owner) {
    if (!env_ || !visitor || archive_path.empty() || archive_path.size() > 4096 ||
        archive_path.front() != '/' || archive_path.find('\0') != std::string::npos)
        return Fail(error, "invalid boot archive path or DEX visitor");
    const std::string archive_detail = " owner=" + DiscoveryField(owner) + " source=" + DiscoveryField(archive_path);
    DiscoveryStage open_stage(observer_, "archive_open", archive_detail);
    LocalFrame frame(env_);
    if (!frame.valid(error)) return false;
    jclass zip_class = env_->FindClass("java/util/zip/ZipFile");
    if (!Require(env_, zip_class, "finding public ZipFile", error)) return false;
    jclass entry_class = env_->FindClass("java/util/zip/ZipEntry");
    if (!Require(env_, entry_class, "finding public ZipEntry", error)) return false;
    jclass enumeration_class = env_->FindClass("java/util/Enumeration");
    if (!Require(env_, enumeration_class, "finding public Enumeration", error)) return false;
    jclass stream_class = env_->FindClass("java/io/InputStream");
    if (!Require(env_, stream_class, "finding public InputStream", error)) return false;
    jmethodID constructor = env_->GetMethodID(zip_class, "<init>", "(Ljava/lang/String;)V");
    if (!Require(env_, constructor, "resolving ZipFile constructor", error)) return false;
    jmethodID zip_close = env_->GetMethodID(zip_class, "close", "()V");
    if (!Require(env_, zip_close, "resolving ZipFile.close", error)) return false;
    jmethodID entries = env_->GetMethodID(zip_class, "entries", "()Ljava/util/Enumeration;");
    if (!Require(env_, entries, "resolving ZipFile.entries", error)) return false;
    jmethodID get_entry = env_->GetMethodID(zip_class, "getEntry", "(Ljava/lang/String;)Ljava/util/zip/ZipEntry;");
    if (!Require(env_, get_entry, "resolving ZipFile.getEntry", error)) return false;
    jmethodID open_stream = env_->GetMethodID(zip_class, "getInputStream", "(Ljava/util/zip/ZipEntry;)Ljava/io/InputStream;");
    if (!Require(env_, open_stream, "resolving ZipFile.getInputStream", error)) return false;
    jmethodID more = env_->GetMethodID(enumeration_class, "hasMoreElements", "()Z");
    if (!Require(env_, more, "resolving Enumeration.hasMoreElements", error)) return false;
    jmethodID next = env_->GetMethodID(enumeration_class, "nextElement", "()Ljava/lang/Object;");
    if (!Require(env_, next, "resolving Enumeration.nextElement", error)) return false;
    jmethodID entry_name = env_->GetMethodID(entry_class, "getName", "()Ljava/lang/String;");
    if (!Require(env_, entry_name, "resolving ZipEntry.getName", error)) return false;
    jmethodID entry_size = env_->GetMethodID(entry_class, "getSize", "()J");
    if (!Require(env_, entry_size, "resolving ZipEntry.getSize", error)) return false;
    jmethodID read = env_->GetMethodID(stream_class, "read", "([B)I");
    if (!Require(env_, read, "resolving InputStream.read", error)) return false;
    jmethodID stream_close = env_->GetMethodID(stream_class, "close", "()V");
    if (!Require(env_, stream_close, "resolving InputStream.close", error)) return false;
    jstring path = env_->NewStringUTF(archive_path.c_str());
    if (!Require(env_, path, "creating boot archive path", error)) return false;
    jobject zip = env_->NewObject(zip_class, constructor, path);
    if (!Require(env_, zip, "opening boot archive " + archive_path, error)) return false;
    open_stage.Finish();
    ScopedClose close_zip(env_, zip, zip_close);
    DiscoveryStage entries_stage(observer_, "archive_entries", archive_detail);
    jobject enumeration = env_->CallObjectMethod(zip, entries);
    if (!Require(env_, enumeration, "enumerating boot archive " + archive_path, error)) return false;
    struct Entry { uint32_t index; std::string name; jlong size; };
    std::vector<Entry> selected;
    std::set<uint32_t> seen;
    std::size_t declared_bytes = 0;
    for (;;) {
        const jboolean has_more = env_->CallBooleanMethod(enumeration, more);
        if (!Check(env_, "advancing boot archive enumeration", error)) return false;
        if (!has_more) break;
        LocalFrame entry_frame(env_);
        if (!entry_frame.valid(error)) return false;
        jobject entry = env_->CallObjectMethod(enumeration, next);
        if (!Require(env_, entry, "reading boot archive entry", error)) return false;
        auto java_name = static_cast<jstring>(env_->CallObjectMethod(entry, entry_name));
        if (!Require(env_, java_name, "reading boot archive entry name", error)) return false;
        std::string name;
        if (!StringBytes(env_, java_name, &name, 4096, "boot archive entry name", error)) return false;
        const uint32_t index = DexEntryIndex(name);
        if (!index) continue;
        if (!seen.insert(index).second) return Fail(error, "duplicate multidex entry " + name);
        if (selected.size() >= kMaxDexEntries) return Fail(error, "boot archive DEX entry limit reached");
        const jlong size = env_->CallLongMethod(entry, entry_size);
        if (!Check(env_, "reading DEX entry size", error)) return false;
        if (size < -1 || (size >= 0 && static_cast<uint64_t>(size) > kMaxDexBytes))
            return Fail(error, "oversized or invalid DEX entry " + archive_path + "!/" + name);
        if (size >= 0) declared_bytes += static_cast<std::size_t>(size);
        if (declared_bytes > kMaxArchiveDexBytes) return Fail(error, "boot archive DEX byte limit reached");
        selected.push_back({index, std::move(name), size});
    }
    std::sort(selected.begin(), selected.end(), [](const Entry& a, const Entry& b) { return a.index < b.index; });
    entries_stage.Finish(" dex_entries=" + std::to_string(selected.size()) + " declared_bytes=" + std::to_string(declared_bytes));
    std::size_t consumed_bytes = 0;
    for (const Entry& selected_entry : selected) {
        DiscoveryStage read_stage(observer_, "dex_read", " owner=" + DiscoveryField(owner) +
            " source=" + DiscoveryField(archive_path + "!/" + selected_entry.name) +
            " declared_bytes=" + std::to_string(selected_entry.size));
        LocalFrame entry_frame(env_);
        if (!entry_frame.valid(error)) return false;
        jstring name = env_->NewStringUTF(selected_entry.name.c_str());
        if (!Require(env_, name, "creating selected DEX entry name", error)) return false;
        jobject entry = env_->CallObjectMethod(zip, get_entry, name);
        if (!Require(env_, entry, "opening selected DEX entry", error)) return false;
        jobject stream = env_->CallObjectMethod(zip, open_stream, entry);
        if (!Require(env_, stream, "opening DEX input stream", error)) return false;
        ScopedClose close_stream(env_, stream, stream_close);
        jbyteArray chunk = env_->NewByteArray(kReadChunkBytes);
        if (!Require(env_, chunk, "allocating DEX read buffer", error)) return false;
        backend::common::os::detail::DexImage image{archive_path, selected_entry.name, {}};
        if (selected_entry.size > 0) image.bytes.reserve(static_cast<std::size_t>(selected_entry.size));
        unsigned empty_reads = 0;
        for (;;) {
            const jint count = env_->CallIntMethod(stream, read, chunk);
            if (!Check(env_, "reading DEX input stream", error)) return false;
            if (count == -1) break;
            if (count < -1 || count > kReadChunkBytes) return Fail(error, "invalid DEX input stream length");
            if (!count) {
                if (++empty_reads > 4) return Fail(error, "DEX input stream made no progress");
                continue;
            }
            empty_reads = 0;
            const std::size_t amount = static_cast<std::size_t>(count);
            if (amount > kMaxDexBytes - image.bytes.size() || amount > kMaxArchiveDexBytes - consumed_bytes)
                return Fail(error, "decompressed DEX exceeds the bootstrap byte bound");
            const std::size_t old_size = image.bytes.size();
            image.bytes.resize(old_size + amount);
            env_->GetByteArrayRegion(chunk, 0, count, reinterpret_cast<jbyte*>(image.bytes.data() + old_size));
            if (!Check(env_, "copying DEX bytes", error)) return false;
            consumed_bytes += amount;
        }
        if (selected_entry.size >= 0 && image.bytes.size() != static_cast<std::size_t>(selected_entry.size))
            return Fail(error, "DEX decompressed size differs from its archive entry");
        if (!close_stream.Close("closing DEX input stream", error)) return false;
        read_stage.Finish(" bytes=" + std::to_string(image.bytes.size()));
        DexVisitResult decision;
        try {
            decision = visitor(image, error);
        } catch (const std::exception& exception) {
            return Fail(error, std::string("DEX visitor failed: ") + exception.what());
        }
        if (decision == DexVisitResult::Error) return false;
        if (decision == DexVisitResult::Stop) break;
    }
    DiscoveryStage close_stage(observer_, "archive_close", archive_detail);
    return close_zip.Close("closing boot archive", error);
}

}  // namespace backend::android17::os::detail
