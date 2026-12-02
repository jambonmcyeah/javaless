#include <javaless/backend/jni/context.hpp>

#include <javaless/app/activity_session.hpp>
#include <javaless/integration/context.hpp>

#include <array>
#include <cstdio>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>

namespace {

namespace reference = javaless::backend::jni;
int checks = 0;
int failures = 0;

void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", description);
    }
}

void require(bool condition, const char* description) noexcept {
    if (!condition) {
        std::fprintf(stderr, "Fixture setup failed: %s\n", description);
        std::terminate();
    }
}

void clean(javaless::ref<JNIEnv> environment) noexcept {
    require(!environment->ExceptionCheck(), "unexpected pending Java exception in harness");
}

[[nodiscard]] jfieldID field(javaless::ref<JNIEnv> environment, jobject object,
        const char* name, const char* signature) noexcept {
    jclass type = environment->GetObjectClass(object);
    clean(environment);
    require(type != nullptr, "fixture class");
    jfieldID id = environment->GetFieldID(type, name, signature);
    clean(environment);
    environment->DeleteLocalRef(type);
    require(id != nullptr, name);
    return id;
}

[[nodiscard]] jint integer(javaless::ref<JNIEnv> environment, jobject object, const char* name) noexcept {
    const jint value = environment->GetIntField(object, field(environment, object, name, "I"));
    clean(environment);
    return value;
}

void set_integer(javaless::ref<JNIEnv> environment, jobject object, const char* name, jint value) noexcept {
    environment->SetIntField(object, field(environment, object, name, "I"), value);
    clean(environment);
}

void set_boolean(javaless::ref<JNIEnv> environment, jobject object, const char* name, bool value) noexcept {
    environment->SetBooleanField(object, field(environment, object, name, "Z"), value ? JNI_TRUE : JNI_FALSE);
    clean(environment);
}

[[nodiscard]] jobject object_field(javaless::ref<JNIEnv> environment, jobject object,
        const char* name, const char* signature) noexcept {
    jobject value = environment->GetObjectField(object, field(environment, object, name, signature));
    clean(environment);
    require(value != nullptr, name);
    return value;
}

void set_object(javaless::ref<JNIEnv> environment, jobject object, const char* name,
        const char* signature, jobject value) noexcept {
    environment->SetObjectField(object, field(environment, object, name, signature), value);
    clean(environment);
}

template<class T, class Error>
[[nodiscard]] bool failed_as(reference::Result<T> result) noexcept {
    return !result && std::holds_alternative<Error>(result.error());
}

template<class T>
[[nodiscard]] bool java_failure(reference::Result<T> result, std::string_view operation) noexcept {
    const auto* error = result ? nullptr : std::get_if<reference::JavaException>(&result.error());
    return error && error->operation == operation;
}

class FrontendProbe final : public javaless::app::Activity<> {
public:
    [[nodiscard]] javaless::Status<> on_create(javaless::ref<javaless::content::Context<>> context) noexcept override {
        received_context.emplace(context);
        package = context->package_name();
        size = context->window()->extent();
        return context->window()->redraw();
    }
    std::optional<javaless::ref<javaless::content::Context<>>> received_context;
    std::string_view package;
    javaless::graphics::Extent<> size{};
};

void exercise(javaless::ref<JNIEnv> environment) noexcept {
    using reference::State;
    using Extent = javaless::graphics::Extent<>;
    using BackendExtent = reference::Types::Extent;
    static_assert(noexcept(State::create(nullptr, nullptr)));
    static_assert(noexcept(reference::Provider::finish(std::declval<javaless::ref<State>>())));
    static_assert(!std::same_as<Extent, BackendExtent>);
    static_assert(!std::is_polymorphic_v<State>);
    static_assert(!std::is_polymorphic_v<javaless::content::Context<>>);
    static_assert(noexcept(std::declval<State&>().refresh_window()));
    static_assert(std::is_nothrow_destructible_v<State>);
    static_assert(!std::is_move_constructible_v<State>);

    require(environment->PushLocalFrame(48) == JNI_OK, "test local frame");
    jclass activity_class = environment->FindClass("android/app/Activity");
    clean(environment);
    require(activity_class != nullptr, "Activity fixture class");
    jmethodID constructor = environment->GetMethodID(activity_class, "<init>", "()V");
    clean(environment);
    require(constructor != nullptr, "Activity fixture constructor");
    jobject activity = environment->NewObjectA(activity_class, constructor, nullptr);
    clean(environment);
    require(activity != nullptr, "Activity fixture instance");
    jobject window = object_field(environment, activity, "window", "Landroid/view/Window;");
    jobject view = object_field(environment, window, "decorView", "Landroid/view/View;");

    check(failed_as<std::unique_ptr<State>, reference::InvalidArgument>(State::create(nullptr, activity)),
          "null JNIEnv is an ordinary factory error");
    check(failed_as<std::unique_ptr<State>, reference::InvalidArgument>(State::create(&environment.get(), nullptr)),
          "null Activity is an ordinary factory error");
    jstring wrong_type = environment->NewStringUTF("not an Activity");
    clean(environment);
    check(failed_as<std::unique_ptr<State>, reference::InvalidArgument>(State::create(&environment.get(), wrong_type)),
          "factory validates the Activity type before invocation");

    set_boolean(environment, activity, "throwPackage", true);
    check(java_failure(State::create(&environment.get(), activity), "Activity.getPackageName"),
          "factory translates a real Java exception");
    check(!environment->ExceptionCheck(), "failed factory clears its Java exception");
    set_boolean(environment, activity, "throwPackage", false);
    set_object(environment, activity, "packageName", "Ljava/lang/String;", nullptr);
    check(failed_as<std::unique_ptr<State>, reference::NullJavaObject>(State::create(&environment.get(), activity)),
          "null package name is reported without invoking string JNI on null");
    jstring package = environment->NewStringUTF("org.javaless.jnifixture");
    clean(environment);
    set_object(environment, activity, "packageName", "Ljava/lang/String;", package);

    {
        auto result = State::create(&environment.get(), activity);
        require(result.has_value(), "valid JNI backend");
        auto backend = std::move(*result);
        auto context = javaless::integration::ContextAccess::create(*backend);
        javaless::ref<javaless::content::Context<>> frontend = context;
        auto frontend_window = frontend->window();
        check(frontend->package_name() == "org.javaless.jnifixture", "package comes from Activity.getPackageName");
        check(frontend_window->extent() == Extent{640, 480}, "initial extent comes from Java View getters");
        check(integer(environment, view, "widthCalls") == 1 && integer(environment, view, "heightCalls") == 1,
              "both Java extent getters actually ran");
        const jint package_calls = integer(environment, activity, "packageCalls");
        static_cast<void>(frontend->package_name());
        static_cast<void>(frontend->package_name());
        check(integer(environment, activity, "packageCalls") == package_calls, "borrowed package name uses one retained copy");
        check(frontend_window->redraw().has_value() && integer(environment, view, "invalidateCalls") == 1,
              "shared Window redraw really invokes View.invalidate");
        check(frontend->finish().has_value() && integer(environment, activity, "finishCalls") == 1,
              "shared Context finish really invokes Activity.finish");
        const bool capabilities_empty = frontend->capabilities() == javaless::os::Capabilities<>{};
        check(capabilities_empty, "partial facade does not advertise renderer, lifecycle, input or services");

        FrontendProbe probe;
        javaless::app::ActivitySession<> session(probe, frontend);
        check(session.create().has_value() && probe.received_context && std::addressof(**probe.received_context) == std::addressof(*frontend) &&
                  probe.package == frontend->package_name() && probe.size == Extent{640, 480},
              "statically selected ActivitySession can deliver the JNI Context to a frontend");
        check(integer(environment, view, "invalidateCalls") == 2, "frontend callback reaches the same real Java View");
        check(session.destroy().has_value(), "explicit test-driven lifecycle completes");

        set_integer(environment, view, "width", 800);
        set_integer(environment, view, "height", 600);
        auto resized = backend->refresh_window();
        check(resized && *resized == BackendExtent{800, 600} && frontend_window->extent() == Extent{800, 600},
              "explicit refresh updates the shared Window extent");
        set_boolean(environment, view, "throwWidth", true);
        check(java_failure(backend->refresh_window(), "View.getWidth"), "width exception identifies the actual failing method");
        check(!environment->ExceptionCheck() && frontend_window->extent() == Extent{800, 600},
              "width failure clears pending exception and preserves the last good extent");
        set_boolean(environment, view, "throwWidth", false);
        set_integer(environment, view, "width", 999);
        set_boolean(environment, view, "throwHeight", true);
        check(java_failure(backend->refresh_window(), "View.getHeight"), "height exception is reported after width succeeds");
        check(frontend_window->extent() == Extent{800, 600}, "height failure never partially commits width");
        set_boolean(environment, view, "throwHeight", false);
        set_integer(environment, view, "height", -1);
        check(failed_as<BackendExtent, reference::InvalidExtent>(backend->refresh_window()), "negative Java dimensions are rejected");
        check(frontend_window->extent() == Extent{800, 600}, "invalid dimensions preserve cached extent");
        set_integer(environment, view, "width", 0);
        set_integer(environment, view, "height", 0);
        auto unlaid = backend->refresh_window();
        check(unlaid && *unlaid == BackendExtent{0, 0}, "not-yet-laid-out zero size is retained honestly");

        set_boolean(environment, activity, "throwWindow", true);
        check(java_failure(backend->request_redraw(), "Activity.getWindow"), "window lookup exception is translated");
        set_boolean(environment, activity, "throwWindow", false);
        set_object(environment, activity, "window", "Landroid/view/Window;", nullptr);
        check(failed_as<void, reference::NullJavaObject>(backend->request_redraw()), "unattached Activity has no fabricated Window");
        set_object(environment, activity, "window", "Landroid/view/Window;", window);
        set_boolean(environment, window, "throwDecor", true);
        check(java_failure(backend->request_redraw(), "Window.getDecorView"), "decor lookup exception is translated");
        set_boolean(environment, window, "throwDecor", false);
        set_object(environment, window, "decorView", "Landroid/view/View;", nullptr);
        check(failed_as<void, reference::NullJavaObject>(backend->request_redraw()), "null decor is reported");
        set_object(environment, window, "decorView", "Landroid/view/View;", view);

        set_boolean(environment, view, "throwInvalidate", true);
        check(java_failure(backend->request_redraw(), "View.invalidate"), "detailed redraw preserves its Java error alternative");
        const auto redraw = frontend_window->redraw();
        check(!redraw && redraw.error().code == javaless::ErrorCode<>::platform_error() &&
                  redraw.error().message.find("View.invalidate") != std::string::npos,
              "shared Window maps a Java failure into its existing Status contract");
        check(!environment->ExceptionCheck(), "failed redraw does not leave a pending Java exception");
        set_boolean(environment, view, "throwInvalidate", false);
        check(frontend_window->redraw().has_value(), "redraw can succeed after a Java failure");
        set_boolean(environment, activity, "throwFinish", true);
        check(java_failure(backend->request_finish(), "Activity.finish"), "detailed finish preserves its Java error alternative");
        const auto finish = frontend->finish();
        check(!finish && finish.error().code == javaless::ErrorCode<>::platform_error(),
              "shared Context reports failed Java finish");
        set_boolean(environment, activity, "throwFinish", false);

        jclass exception_class = environment->FindClass("java/lang/IllegalStateException");
        clean(environment);
        require(exception_class != nullptr, "exception class");
        const jint before = integer(environment, activity, "finishCalls");
        require(environment->ThrowNew(exception_class, "already pending") == JNI_OK, "set pending fixture exception");
        check(java_failure(backend->request_finish(), "backend entry"), "pre-existing pending exception is consumed before method invocation");
        check(!environment->ExceptionCheck() && integer(environment, activity, "finishCalls") == before,
              "pending-exception rejection makes no finish call");

        bool rejected_thread = false;
        std::thread foreign([&]() noexcept {
            rejected_thread = failed_as<void, reference::WrongThread>(backend->request_finish());
        });
        foreign.join();
        check(rejected_thread, "foreign unattached thread is rejected before using JNIEnv");
        check(integer(environment, activity, "finishCalls") == before, "thread rejection makes no Java call");

        environment->DeleteLocalRef(activity);
        activity = nullptr;
        check(frontend->finish().has_value(), "owned global Activity reference survives deletion of caller's local reference");
    }
    clean(environment);
    environment->PopLocalFrame(nullptr);
}

} // namespace

int main(int argc, char** argv) noexcept {
    if (argc != 2) {
        std::fprintf(stderr, "usage: backend-jvm-test <fixture-class-directory>\n");
        return 2;
    }
    std::string classpath = "-Djava.class.path=" + std::string(argv[1]);
    char checked[] = "-Xcheck:jni";
    std::array<JavaVMOption, 2> options{{{classpath.data(), nullptr}, {checked, nullptr}}};
    JavaVMInitArgs arguments{};
    arguments.version = JNI_VERSION_1_8;
    arguments.nOptions = static_cast<jint>(options.size());
    arguments.options = options.data();
    arguments.ignoreUnrecognized = JNI_FALSE;
    JavaVM* vm = nullptr;
    void* raw_environment = nullptr;
    require(JNI_CreateJavaVM(&vm, &raw_environment, &arguments) == JNI_OK, "create real host JVM");
    auto& environment = *static_cast<JNIEnv*>(raw_environment);
    exercise(environment);
    require(vm->DestroyJavaVM() == JNI_OK, "destroy JVM after backend releases its references");
    std::printf("JNI reference backend: %d checks, %d failures (host Java fixtures; Android device not tested)\n",
                checks, failures);
    return failures == 0 ? 0 : 1;
}
