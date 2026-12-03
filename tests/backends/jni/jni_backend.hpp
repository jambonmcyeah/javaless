#pragma once

#include <sdk/content/context.hpp>

#include <jni.h>

#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <variant>

namespace testing::jni {

struct InvalidArgument {
    enum class Reason { null_environment, null_activity, not_an_activity };
    Reason reason;
};
struct JavaException { std::string_view operation; };
struct JniFailure { std::string_view operation; jint status; };
struct NullJavaObject { std::string_view operation; };
struct WrongThread {};
struct InvalidExtent { jint width; jint height; };

using Failure = std::variant<InvalidArgument, JavaException, JniFailure,
                             NullJavaObject, WrongThread, InvalidExtent>;
template<class T>
using Result = std::expected<T, Failure>;

// Test-only frontend adapter. The caller supplies a live Activity and its UI
// thread's JNIEnv. Keep that thread attached and the JVM alive until destruction.
// Each Java exception becomes a Failure and is cleared before returning.
class Backend final : public sdk::content::Context {
public:
    [[nodiscard]] static Result<std::unique_ptr<Backend>> create(
        JNIEnv* environment, jobject activity) noexcept;
    ~Backend() noexcept override;
    Backend(const Backend&) = delete;
    Backend& operator=(const Backend&) = delete;
    Backend(Backend&&) = delete;
    Backend& operator=(Backend&&) = delete;

    [[nodiscard]] sdk::view::Window& window() noexcept override { return window_; }
    [[nodiscard]] core::Status finish() noexcept override;
    [[nodiscard]] std::string_view package_name() const noexcept override { return package_; }
    [[nodiscard]] const sdk::os::Capabilities& capabilities() const noexcept override {
        return capabilities_;
    }

    // Window::extent() cannot return an error. Refresh explicitly on the UI
    // thread; the cached extent changes only after both Java getters succeed.
    [[nodiscard]] Result<core::semantic::Extent> refresh_window() noexcept;
    [[nodiscard]] Result<void> request_redraw() noexcept;
    [[nodiscard]] Result<void> request_finish() noexcept;

private:
    struct Methods {
        jmethodID package_name = nullptr;
        jmethodID finish = nullptr;
        jmethodID window = nullptr;
        jmethodID decor_view = nullptr;
        jmethodID width = nullptr;
        jmethodID height = nullptr;
        jmethodID invalidate = nullptr;
    };

    class Window final : public sdk::view::Window {
    public:
        explicit Window(Backend& owner) noexcept : owner_(owner) {}
        ~Window() noexcept override = default;
        [[nodiscard]] core::semantic::Extent extent() const noexcept override { return owner_.extent_; }
        [[nodiscard]] core::Status redraw() noexcept override;

    private:
        Backend& owner_;
    };

    Backend(JNIEnv& environment, jobject activity, Methods methods,
            std::string package, core::semantic::Extent extent) noexcept;
    [[nodiscard]] Result<void> ready() noexcept;
    // Returned JNI locals belong to the caller's active local frame.
    [[nodiscard]] Result<jobject> decor_view() noexcept;

    JNIEnv& environment_;
    const jobject activity_;
    const Methods methods_;
    const std::thread::id owner_thread_;
    const std::string package_;
    core::semantic::Extent extent_;
    Window window_;
    // Context/window calls alone do not implement a renderer or lifecycle loop.
    inline static constexpr sdk::os::Capabilities capabilities_{};
};

} // namespace testing::jni
