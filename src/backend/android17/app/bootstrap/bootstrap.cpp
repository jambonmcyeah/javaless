#include "backend/android17/os/handoff/bootstrap_state.hpp"
#include "backend/android17/os/protocol/framework_protocol.hpp"
#include "backend/android17/os/bootstrap/framework/framework_discovery.hpp"
#include "backend/android17/os/bootstrap/framework/framework_snapshot.hpp"
#include "backend/android17/os/bootstrap/dex/dex_catalog.hpp"
#include "backend/android17/os/bootstrap/native/codec_compiler.hpp"
#include "backend/android17/os/bootstrap/parcel/codec_dex_binding.hpp"
#include "android17_rect_bindings_llvm.hpp"

#include <android/log.h>
#include <android/native_activity.h>
#include <jni.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <expected>
#include <string>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <unistd.h>
#include <utility>
#include <vector>

extern char** environ;

extern "C" __attribute__((visibility("default")))
void ANativeActivity_onCreate(ANativeActivity*, void*, size_t);

namespace {

constexpr const char* kLogTag = "ExecAppBootstrap";
constexpr const char* kReflectionMetadata = "dev.execapp.REFLECTION_START_SEQ";
constexpr const char* kExecutableName = "libnative_app.so";

bool Fail(std::string* error, const std::string& message) {
    if (error != nullptr) *error = message;
    return false;
}

bool CheckJni(JNIEnv* env, const char* operation, std::string* error) {
    if (!env->ExceptionCheck()) return true;
    // Preserve a concrete platform diagnostic in logcat, then clear the
    // exception so an explicitly enabled alternate lookup can be attempted.
    env->ExceptionDescribe();
    env->ExceptionClear();
    return Fail(error, std::string(operation) + " raised a Java exception (see logcat)");
}

class LocalFrame {
public:
    explicit LocalFrame(JNIEnv* env) : env_(env), active_(env->PushLocalFrame(32) == JNI_OK) {}
    ~LocalFrame() {
        if (active_) env_->PopLocalFrame(nullptr);
    }
    bool active() const { return active_; }
    LocalFrame(const LocalFrame&) = delete;
    LocalFrame& operator=(const LocalFrame&) = delete;

private:
    JNIEnv* env_;
    bool active_;
};

bool ReadStartSeqDirect(ANativeActivity* activity, int64_t* seq, std::string* error) {
    JNIEnv* env = activity->env;
    LocalFrame frame(env);
    if (!CheckJni(env, "allocating JNI local frame", error) || !frame.active()) {
        return Fail(error, "could not allocate JNI local references");
    }

    jclass activity_class = env->FindClass("android/app/Activity");
    if (!CheckJni(env, "finding Activity", error) || activity_class == nullptr) return false;
    jfieldID main_thread_field = env->GetFieldID(
        activity_class, "mMainThread", "Landroid/app/ActivityThread;");
    if (!CheckJni(env, "resolving Activity.mMainThread", error) || main_thread_field == nullptr) {
        return Fail(error, "Activity.mMainThread is unavailable through direct JNI");
    }
    jobject main_thread = env->GetObjectField(activity->clazz, main_thread_field);
    if (!CheckJni(env, "reading Activity.mMainThread", error) || main_thread == nullptr) {
        return Fail(error, "NativeActivity has no readable ActivityThread");
    }

    jclass thread_class = env->FindClass("android/app/ActivityThread");
    if (!CheckJni(env, "finding ActivityThread", error) || thread_class == nullptr) return false;
    jfieldID seq_field = env->GetFieldID(thread_class, "mStartSeq", "J");
    if (!CheckJni(env, "resolving ActivityThread.mStartSeq", error) || seq_field == nullptr) {
        return Fail(error, "ActivityThread.mStartSeq is unavailable through direct JNI");
    }
    const jlong value = env->GetLongField(main_thread, seq_field);
    if (!CheckJni(env, "reading ActivityThread.mStartSeq", error)) return false;
    if (value <= 0) return Fail(error, "ActivityThread.mStartSeq is not positive");
    *seq = static_cast<int64_t>(value);
    return true;
}

// Read an explicit manifest opt-in using public framework methods only. Ask
// PackageManager for GET_META_DATA because Context.getApplicationInfo() need
// not have populated ApplicationInfo.metaData.
bool ReflectionExperimentEnabled(ANativeActivity* activity, bool* enabled,
                                 std::string* error) {
    *enabled = false;
    JNIEnv* env = activity->env;
    LocalFrame frame(env);
    if (!CheckJni(env, "allocating metadata JNI frame", error) || !frame.active()) return false;

    jclass context_class = env->FindClass("android/content/Context");
    if (!CheckJni(env, "finding Context", error) || context_class == nullptr) return false;
    jmethodID get_pm = env->GetMethodID(
        context_class, "getPackageManager", "()Landroid/content/pm/PackageManager;");
    if (!CheckJni(env, "resolving getPackageManager", error) || get_pm == nullptr) return false;
    jmethodID get_package = env->GetMethodID(
        context_class, "getPackageName", "()Ljava/lang/String;");
    if (!CheckJni(env, "resolving getPackageName", error) || get_package == nullptr) return false;
    jobject package_manager = env->CallObjectMethod(activity->clazz, get_pm);
    if (!CheckJni(env, "calling getPackageManager", error) || package_manager == nullptr) return false;
    jobject package_name = env->CallObjectMethod(activity->clazz, get_package);
    if (!CheckJni(env, "calling getPackageName", error) || package_name == nullptr) return false;

    jclass pm_class = env->FindClass("android/content/pm/PackageManager");
    if (!CheckJni(env, "finding PackageManager", error) || pm_class == nullptr) return false;
    jmethodID get_info = env->GetMethodID(
        pm_class, "getApplicationInfo", "(Ljava/lang/String;I)Landroid/content/pm/ApplicationInfo;");
    if (!CheckJni(env, "resolving getApplicationInfo", error) || get_info == nullptr) return false;
    constexpr jint kGetMetaData = 0x00000080;  // PackageManager.GET_META_DATA.
    jobject info = env->CallObjectMethod(package_manager, get_info, package_name, kGetMetaData);
    if (!CheckJni(env, "reading application metadata", error) || info == nullptr) return false;

    jclass item_class = env->FindClass("android/content/pm/PackageItemInfo");
    if (!CheckJni(env, "finding PackageItemInfo", error) || item_class == nullptr) return false;
    jfieldID metadata_field = env->GetFieldID(item_class, "metaData", "Landroid/os/Bundle;");
    if (!CheckJni(env, "resolving public metaData field", error) || metadata_field == nullptr) {
        return false;
    }
    jobject metadata = env->GetObjectField(info, metadata_field);
    if (!CheckJni(env, "reading public metaData field", error)) return false;
    if (metadata == nullptr) return true;

    jclass bundle_class = env->FindClass("android/os/Bundle");
    if (!CheckJni(env, "finding Bundle", error) || bundle_class == nullptr) return false;
    jmethodID get_boolean = env->GetMethodID(
        bundle_class, "getBoolean", "(Ljava/lang/String;Z)Z");
    if (!CheckJni(env, "resolving Bundle.getBoolean", error) || get_boolean == nullptr) return false;
    jstring key = env->NewStringUTF(kReflectionMetadata);
    if (!CheckJni(env, "creating metadata key", error) || key == nullptr) return false;
    const jboolean value = env->CallBooleanMethod(metadata, get_boolean, key, JNI_FALSE);
    if (!CheckJni(env, "reading reflection opt-in", error)) return false;
    *enabled = value == JNI_TRUE;
    return true;
}

// Experimental: calls public reflection methods through JNI from the existing
// framework callback. No policy setting, VM exemption, or runtime patch is used.
// The selected Android build may still reject these field lookups.
bool ReadStartSeqReflectively(ANativeActivity* activity, int64_t* seq, std::string* error) {
    JNIEnv* env = activity->env;
    LocalFrame frame(env);
    if (!CheckJni(env, "allocating reflection JNI frame", error) || !frame.active()) return false;

    jclass class_class = env->FindClass("java/lang/Class");
    if (!CheckJni(env, "finding Class", error) || class_class == nullptr) return false;
    jmethodID declared_field = env->GetMethodID(
        class_class, "getDeclaredField", "(Ljava/lang/String;)Ljava/lang/reflect/Field;");
    if (!CheckJni(env, "resolving Class.getDeclaredField", error) || declared_field == nullptr) {
        return false;
    }
    jclass field_class = env->FindClass("java/lang/reflect/Field");
    if (!CheckJni(env, "finding Field", error) || field_class == nullptr) return false;
    jmethodID set_accessible = env->GetMethodID(field_class, "setAccessible", "(Z)V");
    if (!CheckJni(env, "resolving Field.setAccessible", error) || set_accessible == nullptr) return false;
    jmethodID get_object = env->GetMethodID(
        field_class, "get", "(Ljava/lang/Object;)Ljava/lang/Object;");
    if (!CheckJni(env, "resolving Field.get", error) || get_object == nullptr) return false;
    jmethodID get_long = env->GetMethodID(field_class, "getLong", "(Ljava/lang/Object;)J");
    if (!CheckJni(env, "resolving Field.getLong", error) || get_long == nullptr) return false;

    jclass activity_class = env->FindClass("android/app/Activity");
    if (!CheckJni(env, "finding Activity for reflection", error) || activity_class == nullptr) {
        return false;
    }
    jstring thread_name = env->NewStringUTF("mMainThread");
    if (!CheckJni(env, "creating mMainThread name", error) || thread_name == nullptr) return false;
    jobject thread_field = env->CallObjectMethod(activity_class, declared_field, thread_name);
    if (!CheckJni(env, "reflecting Activity.mMainThread", error) || thread_field == nullptr) {
        return false;
    }
    env->CallVoidMethod(thread_field, set_accessible, JNI_TRUE);
    if (!CheckJni(env, "making mMainThread accessible", error)) return false;
    jobject thread = env->CallObjectMethod(thread_field, get_object, activity->clazz);
    if (!CheckJni(env, "reflectively reading mMainThread", error) || thread == nullptr) return false;

    jclass thread_class = env->FindClass("android/app/ActivityThread");
    if (!CheckJni(env, "finding ActivityThread for reflection", error) || thread_class == nullptr) {
        return false;
    }
    jstring seq_name = env->NewStringUTF("mStartSeq");
    if (!CheckJni(env, "creating mStartSeq name", error) || seq_name == nullptr) return false;
    jobject seq_field = env->CallObjectMethod(thread_class, declared_field, seq_name);
    if (!CheckJni(env, "reflecting ActivityThread.mStartSeq", error) || seq_field == nullptr) {
        return false;
    }
    env->CallVoidMethod(seq_field, set_accessible, JNI_TRUE);
    if (!CheckJni(env, "making mStartSeq accessible", error)) return false;
    const jlong value = env->CallLongMethod(seq_field, get_long, thread);
    if (!CheckJni(env, "reflectively reading mStartSeq", error)) return false;
    if (value <= 0) return Fail(error, "reflective mStartSeq value is not positive");
    *seq = static_cast<int64_t>(value);
    return true;
}

bool CaptureStartSequence(ANativeActivity* activity, int64_t* seq, std::string* error) {
    std::string direct_error;
    if (ReadStartSeqDirect(activity, seq, &direct_error)) {
        __android_log_print(ANDROID_LOG_INFO, kLogTag, "Captured startSeq through direct JNI");
        return true;
    }
    __android_log_print(ANDROID_LOG_WARN, kLogTag, "Direct startSeq lookup failed: %s",
                        direct_error.c_str());
    bool enabled = false;
    std::string metadata_error;
    if (!ReflectionExperimentEnabled(activity, &enabled, &metadata_error)) {
        return Fail(error, direct_error + "; could not read reflection opt-in: " + metadata_error);
    }
    if (!enabled) {
        return Fail(error, direct_error + "; public-reflection experiment is disabled in the manifest");
    }
    __android_log_print(ANDROID_LOG_WARN, kLogTag,
                        "Trying explicitly enabled public-reflection experiment; success is build-dependent");
    if (!ReadStartSeqReflectively(activity, seq, error)) return false;
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "Captured startSeq through experimental reflection");
    return true;
}

struct OutgoingMethodSignature {
    const char* descriptor;
    const char* method;
    const char* signature;
};

// Java interface signatures corresponding to the outgoing wire schemas in
// protocol/source/*.aidl.snapshot. The *Null names in the NDK subsets are local
// aliases; the platform method names below never include that suffix.
// Checking these signatures catches changed argument types/arity, but cannot
// establish the contents of a Parcelable or the oneway flag of an AIDL method.
constexpr OutgoingMethodSignature kOutgoingMethodSignatures[] = {
    {"android.app.IActivityManager", "attachApplication",
     "(Landroid/app/IApplicationThread;J)V"},
    {"android.app.IActivityManager", "finishAttachApplication", "(JJ)V"},
    {"android.app.IActivityClientController", "activityIdle",
     "(Landroid/os/IBinder;Landroid/content/res/Configuration;Z)V"},
    {"android.app.IActivityClientController", "activityResumed", "(Landroid/os/IBinder;Z)V"},
    {"android.app.IActivityClientController", "activityTopResumedStateLost", "(Landroid/os/IBinder;)V"},
    {"android.app.IActivityClientController", "activityPaused", "(Landroid/os/IBinder;)V"},
    {"android.app.IActivityClientController", "activityStopped",
     "(Landroid/os/IBinder;Landroid/os/Bundle;Landroid/os/PersistableBundle;"
     "Landroid/app/HandoffActivityData;Ljava/lang/CharSequence;)V"},
    {"android.app.IActivityClientController", "activityDestroyed", "(Landroid/os/IBinder;)V"},
    {"android.app.IActivityClientController", "finishActivity",
     "(Landroid/os/IBinder;ILandroid/content/Intent;I)Z"},
    {"android.app.IActivityTaskManager", "startActivity",
     "(Landroid/app/IApplicationThread;Ljava/lang/String;Ljava/lang/String;Landroid/content/Intent;"
     "Ljava/lang/String;Landroid/os/IBinder;Ljava/lang/String;IILandroid/app/ProfilerInfo;"
     "Landroid/os/Bundle;)I"},
    {"android.app.IActivityTaskManager", "getActivityClientController",
     "()Landroid/app/IActivityClientController;"},
    {"android.view.IWindowManager", "openSession",
     "(Landroid/view/IWindowSessionCallback;)Landroid/view/IWindowSession;"},
    {"android.view.IWindowSession", "addToDisplay",
     "(Landroid/view/IWindow;Landroid/view/WindowManager$LayoutParams;III"
     "Landroid/view/InputChannel;Landroid/view/WindowRelayoutResult;)I"},
    {"android.view.IWindowSession", "remove", "(Landroid/os/IBinder;)V"},
    {"android.view.IWindowSession", "relayout",
     "(Landroid/view/IWindow;Landroid/view/WindowManager$LayoutParams;IIIIII"
     "Landroid/view/WindowRelayoutResult;Landroid/view/SurfaceControl;)I"},
    {"android.view.IWindowSession", "relayout2",
     "(Landroid/view/IWindow;Landroid/view/WindowManager$LayoutParams;IIIIII"
     "Landroid/view/SurfaceControl;Landroid/view/WindowRelayoutResult;)I"},
    {"android.view.IWindowSession", "finishDrawing",
     "(Landroid/view/IWindow;Landroid/view/SurfaceControl$Transaction;I)V"},
    {"android.view.IWindowSession", "setOnBackInvokedCallbackInfo",
     "(Landroid/view/IWindow;Landroid/window/OnBackInvokedCallbackInfo;)V"},
};

const char* OutgoingSignature(const char* descriptor, const char* method) {
    for (const auto& expected : kOutgoingMethodSignatures) {
        if (std::strcmp(descriptor, expected.descriptor) == 0 &&
            std::strcmp(method, expected.method) == 0) return expected.signature;
    }
    return nullptr;
}

bool CaptureFrameworkTransactions(ANativeActivity* activity,
                                  backend::android17::os::detail::FrameworkTransactionIds* output,
                                  std::string* error) {
    JNIEnv* env = activity->env;
    backend::android17::os::detail::FrameworkTransactionIds captured{};
    size_t remapped = 0;
    size_t signatures_checked = 0;
    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                        "event=framework_transactions_capture_begin count=%zu",
                        backend::android17::os::detail::kFrameworkMethodCount);
    for (size_t i = 0; i < backend::android17::os::detail::kFrameworkMethodCount; ++i) {
        const auto& spec = backend::android17::os::detail::kFrameworkMethodSpecs[i];
        const std::string member = std::string(spec.descriptor) + "$Stub.TRANSACTION_" + spec.method;
        LocalFrame frame(env);
        const std::string frame_operation = "allocating JNI frame for " + member;
        if (!CheckJni(env, frame_operation.c_str(), error)) return false;
        if (!frame.active()) return Fail(error, frame_operation + " failed");

        std::string interface_name(spec.descriptor);
        std::replace(interface_name.begin(), interface_name.end(), '.', '/');
        const std::string stub_name = interface_name + "$Stub";
        jclass stub = env->FindClass(stub_name.c_str());
        const std::string class_operation = "finding " + stub_name + " for " + member;
        if (!CheckJni(env, class_operation.c_str(), error)) return false;
        if (stub == nullptr) return Fail(error, class_operation + " returned null");

        const std::string field_name = "TRANSACTION_" + std::string(spec.method);
        jfieldID field = env->GetStaticFieldID(stub, field_name.c_str(), "I");
        const std::string field_operation = "resolving " + member + " through direct JNI";
        if (!CheckJni(env, field_operation.c_str(), error)) return false;
        if (field == nullptr) return Fail(error, field_operation + " returned null");
        const jint code = env->GetStaticIntField(stub, field);
        const std::string read_operation = "reading " + member;
        if (!CheckJni(env, read_operation.c_str(), error)) return false;
        if (code <= 0 || code > 0x00ffffff) {
            return Fail(error, member + " is outside the Binder user transaction range: " +
                               std::to_string(code));
        }
        // A Java Stub field is already FIRST_CALL_TRANSACTION + the AIDL ID.
        captured[i] = static_cast<uint32_t>(code);

        if (const char* signature = OutgoingSignature(spec.descriptor, spec.method)) {
            jclass interface_class = env->FindClass(interface_name.c_str());
            const std::string interface_operation = "finding " + interface_name + " for signature check";
            if (!CheckJni(env, interface_operation.c_str(), error)) return false;
            if (interface_class == nullptr) return Fail(error, interface_operation + " returned null");
            const std::string method_operation = std::string("checking framework signature ") +
                spec.descriptor + "." + spec.method + signature;
            const jmethodID method = env->GetMethodID(interface_class, spec.method, signature);
            if (!CheckJni(env, method_operation.c_str(), error)) return false;
            if (method == nullptr) return Fail(error, method_operation + " returned null");
            ++signatures_checked;
        }
        if (captured[i] != spec.pinned_code) ++remapped;
        __android_log_print(ANDROID_LOG_INFO, kLogTag,
                            "event=framework_transaction descriptor=%s method=%s code=%u pinned=%u",
                            spec.descriptor, spec.method, captured[i], spec.pinned_code);
    }
    if (!backend::android17::os::detail::ValidateFrameworkTransactions(captured, error)) return false;
    *output = captured;
    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                        "event=framework_transactions_captured count=%zu remapped=%zu outgoing_signatures=%zu",
                        backend::android17::os::detail::kFrameworkMethodCount, remapped, signatures_checked);
    return true;
}

bool ParseFdName(const char* name, int* fd) {
    if (name == nullptr || *name == '\0') return false;
    unsigned int value = 0;
    for (const char* p = name; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
        const auto digit = static_cast<unsigned int>(*p - '0');
        if (value > (static_cast<unsigned int>(INT_MAX) - digit) / 10) return false;
        value = value * 10 + digit;
    }
    *fd = static_cast<int>(value);
    return true;
}

bool IsBinderDevicePath(const std::string& path) {
    if (path == "/dev/binder") return true;
    // A binderfs mount may live below a different /dev subdirectory. Require
    // the exact device basename, excluding vndbinder and hwbinder.
    return path.rfind("/dev/", 0) == 0 && path.size() >= 7 &&
           path.compare(path.size() - 7, 7, "/binder") == 0;
}

bool RetainFrameworkBinderFds(std::vector<int>* retained, std::string* error) {
    std::vector<dev_t> binder_devices;
    for (const char* path : {"/dev/binder", "/dev/binderfs/binder"}) {
        struct stat status {};
        if (stat(path, &status) == 0 && S_ISCHR(status.st_mode)) {
            binder_devices.push_back(status.st_rdev);
        }
    }

    DIR* directory = opendir("/proc/self/fd");
    if (directory == nullptr) {
        return Fail(error, std::string("opening /proc/self/fd: ") + std::strerror(errno));
    }
    struct Candidate {
        int fd;
        dev_t device;
    };
    std::vector<Candidate> candidates;
    int directory_error = 0;
    for (;;) {
        errno = 0;
        dirent* entry = readdir(directory);
        if (entry == nullptr) {
            directory_error = errno;
            break;
        }
        int fd = -1;
        if (!ParseFdName(entry->d_name, &fd)) continue;
        struct stat status {};
        if (fstat(fd, &status) < 0 || !S_ISCHR(status.st_mode)) continue;
        bool matches = std::find(binder_devices.begin(), binder_devices.end(), status.st_rdev) !=
                       binder_devices.end();
        if (!matches && binder_devices.empty()) {
            // Fallback for a differently located binderfs mount. Resolve the
            // open descriptor and independently stat its device pathname.
            const std::string fd_path = "/proc/self/fd/" + std::to_string(fd);
            char target[PATH_MAX + 1];
            const ssize_t length = readlink(fd_path.c_str(), target, PATH_MAX);
            if (length > 0 && length < PATH_MAX) {
                target[length] = '\0';
                struct stat target_status {};
                matches = IsBinderDevicePath(target) && stat(target, &target_status) == 0 &&
                          S_ISCHR(target_status.st_mode) && target_status.st_rdev == status.st_rdev;
            }
        }
        if (matches) candidates.push_back({fd, status.st_rdev});
    }
    closedir(directory);
    if (directory_error != 0) {
        return Fail(error, std::string("enumerating /proc/self/fd: ") + std::strerror(directory_error));
    }
    if (candidates.empty()) {
        return Fail(error, "no existing framework Binder FD matched /dev/binder or binderfs");
    }
    if (candidates.size() > backend::android17::os::detail::kMaxBinderKeepaliveFds) {
        return Fail(error, "too many framework Binder FDs for the handoff format");
    }

    // Enumerate before duplicating so newly created duplicates are never
    // mistaken for additional originals during the /proc iteration.
    std::vector<int> duplicates;
    for (const Candidate& candidate : candidates) {
        const int duplicate = fcntl(candidate.fd, F_DUPFD, 3);
        if (duplicate < 0) {
            const int saved_errno = errno;
            for (int fd : duplicates) close(fd);
            return Fail(error, std::string("duplicating framework Binder FD: ") +
                               std::strerror(saved_errno));
        }
        struct stat status {};
        const int descriptor_flags = fcntl(duplicate, F_GETFD);
        if (fstat(duplicate, &status) < 0 || !S_ISCHR(status.st_mode) ||
            status.st_rdev != candidate.device || descriptor_flags < 0 ||
            fcntl(duplicate, F_SETFD, descriptor_flags & ~FD_CLOEXEC) < 0) {
            close(duplicate);
            for (int fd : duplicates) close(fd);
            return Fail(error, "could not validate a non-CLOEXEC Binder duplicate (descriptor may have changed)");
        }
        duplicates.push_back(duplicate);
        __android_log_print(ANDROID_LOG_INFO, kLogTag, "Retained framework Binder fd=%d as fd=%d",
                            candidate.fd, duplicate);
    }
    *retained = std::move(duplicates);
    return true;
}

bool ExecutableSibling(std::string* path, std::string* error) {
    Dl_info library_info {};
    if (dladdr(reinterpret_cast<const void*>(&ANativeActivity_onCreate), &library_info) == 0 ||
        library_info.dli_fname == nullptr) {
        return Fail(error, "dladdr could not locate libbootstrap.so");
    }
    const std::string library_path(library_info.dli_fname);
    if (library_path.empty() || library_path[0] != '/' || library_path.find('!') != std::string::npos) {
        return Fail(error, "bootstrap is not an extracted filesystem library; extractNativeLibs=true is required");
    }
    const auto slash = library_path.find_last_of('/');
    *path = library_path.substr(0, slash + 1) + kExecutableName;
    struct stat status {};
    if (stat(path->c_str(), &status) < 0 || !S_ISREG(status.st_mode) ||
        access(path->c_str(), X_OK) < 0) {
        return Fail(error, "packaged executable is missing or not executable: " + *path);
    }
    return true;
}

std::string BuildFingerprint() {
    std::string fingerprint;
    const prop_info* property = __system_property_find("ro.build.fingerprint");
    if (property != nullptr) {
        __system_property_read_callback(
            property,
            [](void* cookie, const char*, const char* value, uint32_t) {
                *static_cast<std::string*>(cookie) = value;
            },
            &fingerprint);
    }
    if (fingerprint.size() > backend::android17::os::detail::kMaxBuildIdBytes) {
        fingerprint.resize(backend::android17::os::detail::kMaxBuildIdBytes);
    }
    return fingerprint;
}

[[nodiscard]] std::expected<backend::android17::os::detail::CodecArtifact, std::string>
CompileRectCodec(JNIEnv* env, jobject context,
                 const backend::android17::os::detail::DiscoveryObserver& observer) noexcept {
    namespace codec = backend::android17::os::detail;
    namespace generated_rect = backend::android17::os::generated::nandroid17_5frect;
    constexpr std::string_view owner = "Landroid/graphics/Rect;";
    codec::DiscoveryStage stage(observer, "generated_rect_codec");
    codec::FrameworkSnapshot snapshot(env, observer);
    std::string reason;
    if (!snapshot.Initialize(context, &reason))
        return std::unexpected("Rect snapshot: " + reason);
    codec::BootClasspath boot;
    if (!snapshot.DiscoverBootClasspath(&boot, &reason))
        return std::unexpected("Rect boot classpath: " + reason);
    codec::DexCatalog catalog;
    bool found = false;
    for (const auto& archive : boot.entries) {
        const bool scanned = snapshot.VisitDexEntries(archive,
            [&](const codec::DexImage& image, std::string* error) noexcept {
                const auto added = catalog.add_image(image, owner);
                if (!added) {
                    if (error) *error = added.error();
                    return codec::DexVisitResult::Error;
                }
                found = *added;
                return found ? codec::DexVisitResult::Stop : codec::DexVisitResult::Continue;
            }, &reason, owner);
        if (!scanned) return std::unexpected("Rect DEX discovery: " + reason);
        if (found) break;
    }
    if (!found) return std::unexpected("installed boot classpath has no readable android.graphics.Rect DEX definition");
    const auto& schema = generated_rect::schema;
    const auto semantic_type = std::ranges::find(schema.types, owner, &codec::CodecTypeBinding::java_descriptor);
    if (semantic_type == schema.types.end())
        return std::unexpected("generated Rect schema has no exact Java owner");
    const auto type = static_cast<std::uint32_t>(semantic_type - schema.types.begin());
    const std::array methods{
        codec::SnapshotMethod{std::string{owner}, "readFromParcel", "(Landroid/os/Parcel;)V"},
        codec::SnapshotMethod{std::string{owner}, "writeToParcel", "(Landroid/os/Parcel;I)V"}};
    constexpr std::array roles{codec::CodecOperationRole::read_value, codec::CodecOperationRole::write_value};
    std::vector<codec::CodecRecordPlan> plans;
    plans.reserve(methods.size());
    for (std::size_t index = 0; index < methods.size(); ++index) {
        auto plan = codec::bind_codec_record(schema, type, roles[index], methods[index], catalog);
        if (!plan) return std::unexpected("Rect " + methods[index].name + " DEX binding: " + plan.error().message);
        plans.push_back(std::move(*plan));
    }
    auto artifact = codec::compile_native_codecs(schema, plans);
    if (!artifact) return std::unexpected("Rect native compilation: " + artifact.error().message);
    stage.Finish(" schema=" + artifact->schema_id + " image_bytes=" + std::to_string(artifact->image.size()));
    return std::move(*artifact);
}

[[noreturn]] void StopBootstrap(const std::string& reason) {
    __android_log_print(ANDROID_LOG_ERROR, kLogTag, "BOOTSTRAP_FAILED: %s", reason.c_str());
    _exit(78);
}

}  // namespace

extern "C" __attribute__((visibility("default")))
void ANativeActivity_onCreate(ANativeActivity* activity, void* saved_state, size_t saved_state_size) {
    (void)saved_state;
    (void)saved_state_size;
    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                        "NativeActivity callback pid=%ld uid=%ld; preparing same-PID exec",
                        static_cast<long>(getpid()), static_cast<long>(getuid()));
    if (activity == nullptr || activity->env == nullptr || activity->clazz == nullptr) {
        StopBootstrap("NativeActivity callback did not provide JNI bootstrap state");
    }
    if (getuid() > static_cast<uid_t>(INT32_MAX)) StopBootstrap("UID exceeds handoff representation");

    backend::android17::os::detail::BootstrapState state;
    state.pid = static_cast<int32_t>(getpid());
    state.uid = static_cast<int32_t>(getuid());
    std::string error;
    if (!CaptureStartSequence(activity, &state.start_seq, &error)) StopBootstrap(error);

    std::string executable;
    if (!ExecutableSibling(&executable, &error)) StopBootstrap(error);
    if (!CaptureFrameworkTransactions(activity, &state.framework_transactions, &error)) {
        StopBootstrap(error);
    }
    std::vector<std::string> layout_diagnostics;
    const auto progress_started = std::chrono::steady_clock::now();
    const backend::android17::os::detail::DiscoveryObserver observer = [progress_started](std::string_view line) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - progress_started).count();
        __android_log_print(ANDROID_LOG_INFO, kLogTag, "%.*s bootstrap_elapsed_ms=%lld",
                            static_cast<int>(line.size()), line.data(), static_cast<long long>(elapsed));
    };
    const bool layouts_ready = backend::android17::os::detail::DiscoverFrameworkLayouts(
        activity->env, activity->clazz, &state.framework_layouts, &layout_diagnostics, &error, observer);
    if (!layouts_ready) StopBootstrap(error);
    auto rect_codec = CompileRectCodec(activity->env, activity->clazz, observer);
    if (!rect_codec) StopBootstrap(rect_codec.error());
    auto rect_file = backend::android17::os::detail::seal_codec_artifact(*rect_codec);
    if (!rect_file) StopBootstrap("sealing generated Rect codec: " + rect_file.error().message);
    state.rect_codec = std::move(*rect_codec);
    state.rect_codec_file = std::move(*rect_file);
    backend::android17::os::detail::DiscoveryStage keepalive_stage(observer, "binder_keepalive");
    if (!RetainFrameworkBinderFds(&state.binder_keepalive_fds, &error)) StopBootstrap(error);
    keepalive_stage.Finish();
    state.build_id = BuildFingerprint();

    backend::android17::os::detail::DiscoveryStage handoff_stage(observer, "handoff_create");
    const int handoff_fd = backend::android17::os::detail::CreateHandoff(state, &error);
    if (handoff_fd < 0) StopBootstrap(error);
    handoff_stage.Finish();
    std::string fd_argument = "--handoff-fd=" + std::to_string(handoff_fd);
    char* argv[] = {executable.data(), fd_argument.data(), nullptr};

    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                        "EXEC_BEGIN pid=%d uid=%d startSeq=%lld handoffFd=%d keepaliveCount=%zu executable=%s",
                        state.pid, state.uid, static_cast<long long>(state.start_seq), handoff_fd,
                        state.binder_keepalive_fds.size(), executable.c_str());
    execve(executable.c_str(), argv, environ);
    const int exec_errno = errno;
    StopBootstrap(std::string("execve failed: ") + std::strerror(exec_errno));
}
