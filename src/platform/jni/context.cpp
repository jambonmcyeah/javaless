#include <javaless/backend/jni/context.hpp>

#include <array>
#include <exception>
#include <type_traits>
#include <utility>

namespace javaless::backend::jni {
namespace {

[[nodiscard]] Result<void> java_status(ref<JNIEnv> environment, std::string_view operation) noexcept {
    if (environment->ExceptionCheck()) {
        environment->ExceptionClear();
        return std::unexpected(JavaException{operation});
    }
    return {};
}

class LocalFrame final {
public:
    explicit LocalFrame(ref<JNIEnv> environment) noexcept
        : environment_(environment), status_(environment->PushLocalFrame(12)) {}
    ~LocalFrame() noexcept {
        if (status_ == JNI_OK) { environment_->PopLocalFrame(nullptr); }
    }
    LocalFrame(const LocalFrame&) = delete;
    LocalFrame& operator=(const LocalFrame&) = delete;
    [[nodiscard]] Result<void> status() noexcept {
        if (auto state = java_status(environment_, "PushLocalFrame"); !state) { return state; }
        if (status_ != JNI_OK) { return std::unexpected(JniFailure{"PushLocalFrame", status_}); }
        return {};
    }

private:
    ref<JNIEnv> environment_;
    const jint status_;
};

[[nodiscard]] Result<jclass> find_class(ref<JNIEnv> environment, const char* name) noexcept {
    jclass value = environment->FindClass(name);
    if (auto state = java_status(environment, name); !state) {
        return std::unexpected(state.error());
    }
    if (!value) { return std::unexpected(JniFailure{name, JNI_ERR}); }
    return value;
}

[[nodiscard]] Result<jobject> call_object(ref<JNIEnv> environment, jobject object,
        jmethodID method, std::string_view operation) noexcept {
    jobject value = environment->CallObjectMethodA(object, method, nullptr);
    if (auto state = java_status(environment, operation); !state) {
        return std::unexpected(state.error());
    }
    if (!value) { return std::unexpected(NullJavaObject{operation}); }
    return value;
}

[[nodiscard]] Result<Types::Extent> read_extent(ref<JNIEnv> environment, jobject view,
        jmethodID width_method, jmethodID height_method) noexcept {
    const jint width = environment->CallIntMethodA(view, width_method, nullptr);
    if (auto state = java_status(environment, "View.getWidth"); !state) {
        return std::unexpected(state.error());
    }
    const jint height = environment->CallIntMethodA(view, height_method, nullptr);
    if (auto state = java_status(environment, "View.getHeight"); !state) {
        return std::unexpected(state.error());
    }
    // Zero is a real not-yet-laid-out View; it is not a fabricated window size.
    if (width < 0 || height < 0) { return std::unexpected(InvalidExtent{width, height}); }
    return Types::Extent{width, height};
}

[[nodiscard]] Types::Error context_error(ref<const Failure> failure) noexcept {
    return std::visit([](auto error) noexcept -> Types::Error {
        using T = std::remove_cvref_t<decltype(error)>;
        if constexpr (std::is_same_v<T, InvalidArgument>) {
            return {Types::ErrorCode::invalid_argument(), "JNI backend requires a JNIEnv and Activity"};
        } else if constexpr (std::is_same_v<T, JavaException>) {
            return {Types::ErrorCode::platform_error(), "Java exception from " + std::string(error.operation)};
        } else if constexpr (std::is_same_v<T, JniFailure>) {
            return {Types::ErrorCode::platform_error(), "JNI failure in " + std::string(error.operation), error.status};
        } else if constexpr (std::is_same_v<T, NullJavaObject>) {
            return {Types::ErrorCode::invalid_state(), "Null Java object from " + std::string(error.operation)};
        } else if constexpr (std::is_same_v<T, WrongThread>) {
            return {Types::ErrorCode::invalid_state(), "JNI backend must be used on its creating UI thread"};
        } else {
            return {Types::ErrorCode::platform_error(), "Java View reported a negative extent"};
        }
    }, *failure);
}

[[nodiscard]] Types::Status context_status(Result<void> result) noexcept {
    if (!result) { return std::unexpected(context_error(result.error())); }
    return {};
}

} // namespace

Result<std::unique_ptr<State>> State::create(JNIEnv* environment, jobject activity) noexcept {
    if (!environment) {
        return std::unexpected(InvalidArgument{InvalidArgument::Reason::null_environment});
    }
    if (auto state = java_status(*environment, "backend entry"); !state) {
        return std::unexpected(state.error());
    }
    if (!activity) {
        return std::unexpected(InvalidArgument{InvalidArgument::Reason::null_activity});
    }
    LocalFrame frame(*environment);
    if (auto state = frame.status(); !state) { return std::unexpected(state.error()); }
    auto activity_class = find_class(*environment, "android/app/Activity");
    if (!activity_class) { return std::unexpected(activity_class.error()); }
    const bool correct_type = environment->IsInstanceOf(activity, *activity_class);
    if (auto state = java_status(*environment, "Activity type check"); !state) {
        return std::unexpected(state.error());
    }
    if (!correct_type) {
        return std::unexpected(InvalidArgument{InvalidArgument::Reason::not_an_activity});
    }
    auto window_class = find_class(*environment, "android/view/Window");
    if (!window_class) { return std::unexpected(window_class.error()); }
    auto view_class = find_class(*environment, "android/view/View");
    if (!view_class) { return std::unexpected(view_class.error()); }
    Methods methods;
    struct Lookup { jclass type; const char* name; const char* signature; jmethodID* destination; };
    const std::array lookups{
        Lookup{*activity_class, "getPackageName", "()Ljava/lang/String;", &methods.package_name},
        Lookup{*activity_class, "finish", "()V", &methods.finish},
        Lookup{*activity_class, "getWindow", "()Landroid/view/Window;", &methods.window},
        Lookup{*window_class, "getDecorView", "()Landroid/view/View;", &methods.decor_view},
        Lookup{*view_class, "getWidth", "()I", &methods.width},
        Lookup{*view_class, "getHeight", "()I", &methods.height},
        Lookup{*view_class, "invalidate", "()V", &methods.invalidate},
    };
    for (const auto& lookup : lookups) {
        *lookup.destination = environment->GetMethodID(lookup.type, lookup.name, lookup.signature);
        if (auto state = java_status(*environment, lookup.name); !state) {
            return std::unexpected(state.error());
        }
        if (!*lookup.destination) { return std::unexpected(JniFailure{lookup.name, JNI_ERR}); }
    }
    auto package_object = call_object(*environment, activity, methods.package_name, "Activity.getPackageName");
    if (!package_object) { return std::unexpected(package_object.error()); }
    const auto package_string = static_cast<jstring>(*package_object);
    const char* package_bytes = environment->GetStringUTFChars(package_string, nullptr);
    if (auto state = java_status(*environment, "GetStringUTFChars"); !state) {
        if (package_bytes) { environment->ReleaseStringUTFChars(package_string, package_bytes); }
        return std::unexpected(state.error());
    }
    if (!package_bytes) { return std::unexpected(JniFailure{"GetStringUTFChars", JNI_ENOMEM}); }
    std::string package(package_bytes);
    environment->ReleaseStringUTFChars(package_string, package_bytes);
    auto window = call_object(*environment, activity, methods.window, "Activity.getWindow");
    if (!window) { return std::unexpected(window.error()); }
    auto view = call_object(*environment, *window, methods.decor_view, "Window.getDecorView");
    if (!view) { return std::unexpected(view.error()); }
    auto extent = read_extent(*environment, *view, methods.width, methods.height);
    if (!extent) { return std::unexpected(extent.error()); }
    jobject global = environment->NewGlobalRef(activity);
    if (auto state = java_status(*environment, "NewGlobalRef"); !state) {
        if (global) { environment->DeleteGlobalRef(global); }
        return std::unexpected(state.error());
    }
    if (!global) { return std::unexpected(JniFailure{"NewGlobalRef", JNI_ENOMEM}); }
    return std::unique_ptr<State>(new State(*environment, global, methods, std::move(package), *extent));
}

State::State(ref<JNIEnv> environment, jobject activity, Methods methods,
        std::string package, Types::Extent extent) noexcept
    : environment_(environment), activity_(activity), methods_(methods),
      owner_thread_(std::this_thread::get_id()), package_(std::move(package)),
      extent_(extent) {}

State::~State() noexcept {
    // A foreign JNIEnv cannot safely release the reference. This is a violated
    // owner-thread lifetime precondition, not a recoverable operation failure.
    if (std::this_thread::get_id() != owner_thread_) { std::terminate(); }
    environment_->DeleteGlobalRef(activity_);
}

Result<void> State::ready() noexcept {
    if (std::this_thread::get_id() != owner_thread_) { return std::unexpected(WrongThread{}); }
    return java_status(environment_, "backend entry");
}

Result<jobject> State::decor_view() noexcept {
    auto window = call_object(environment_, activity_, methods_.window, "Activity.getWindow");
    if (!window) { return std::unexpected(window.error()); }
    return call_object(environment_, *window, methods_.decor_view, "Window.getDecorView");
}

Result<Types::Extent> State::refresh_window() noexcept {
    if (auto state = ready(); !state) { return std::unexpected(state.error()); }
    LocalFrame frame(environment_);
    if (auto state = frame.status(); !state) { return std::unexpected(state.error()); }
    auto view = decor_view();
    if (!view) { return std::unexpected(view.error()); }
    auto extent = read_extent(environment_, *view, methods_.width, methods_.height);
    if (!extent) { return std::unexpected(extent.error()); }
    extent_ = *extent;
    return extent_;
}

Result<void> State::request_redraw() noexcept {
    if (auto state = ready(); !state) { return state; }
    LocalFrame frame(environment_);
    if (auto state = frame.status(); !state) { return state; }
    auto view = decor_view();
    if (!view) { return std::unexpected(view.error()); }
    environment_->CallVoidMethodA(*view, methods_.invalidate, nullptr);
    return java_status(environment_, "View.invalidate");
}

Result<void> State::request_finish() noexcept {
    if (auto state = ready(); !state) { return state; }
    environment_->CallVoidMethodA(activity_, methods_.finish, nullptr);
    return java_status(environment_, "Activity.finish");
}

Provider::Status Provider::finish(ref<State> state) noexcept {
    return context_status(state->request_finish());
}
Provider::Status Provider::redraw(ref<State> state) noexcept {
    return context_status(state->request_redraw());
}

} // namespace javaless::backend::jni
