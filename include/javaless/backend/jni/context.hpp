#pragma once

#include <javaless/backend/contracts.hpp>

#include <jni.h>

#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <variant>

namespace jl::backend::jni {

struct Domain {};
using Types = backend::ContextTypes<Domain>;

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

struct Provider;

// JNI backend state. The caller supplies a live Activity and its UI thread's
// JNIEnv. Keep that thread attached and the JVM alive until destruction. Java
// exceptions become typed Failure values and are cleared before returning.
class State final {
public:
    [[nodiscard]] static Result<std::unique_ptr<State>> create(
        JNIEnv* environment, jobject activity) noexcept;
    ~State() noexcept;
    State(const State&) = delete;
    State& operator=(const State&) = delete;
    State(State&&) = delete;
    State& operator=(State&&) = delete;

    // Refresh explicitly on the UI thread. The cached backend extent changes
    // only after both Java getters succeed. No frontend type crosses this API.
    [[nodiscard]] Result<Types::Extent> refresh_window() noexcept;
    [[nodiscard]] Result<void> request_redraw() noexcept;
    [[nodiscard]] Result<void> request_finish() noexcept;

private:
    friend struct Provider;
    struct Methods {
        jmethodID package_name = nullptr;
        jmethodID finish = nullptr;
        jmethodID window = nullptr;
        jmethodID decor_view = nullptr;
        jmethodID width = nullptr;
        jmethodID height = nullptr;
        jmethodID invalidate = nullptr;
    };

    State(ref<JNIEnv> environment, jobject activity, Methods methods,
            std::string package, Types::Extent extent) noexcept;
    [[nodiscard]] Result<void> ready() noexcept;
    // Returned JNI locals belong to the caller's active local frame.
    [[nodiscard]] Result<jobject> decor_view() noexcept;

    ref<JNIEnv> environment_;
    const jobject activity_;
    const Methods methods_;
    const std::thread::id owner_thread_;
    const std::string package_;
    Types::Extent extent_;
};

// This provider is selected at compilation, not stored as a runtime object.
// Cached getters inline. JNI work remains in direct out-of-line leaf calls.
struct Provider : Types {
    using State = jni::State;
    inline static constexpr auto kind = backend::Kind::jni;

    [[nodiscard]] [[clang::always_inline]] static inline Extent extent(ref<const State> state) noexcept { return state->extent_; }
    [[nodiscard]] [[clang::always_inline]] static inline std::string_view package_name(ref<const State> state) noexcept {
        return state->package_;
    }
    [[nodiscard]] [[clang::always_inline]] static inline Capabilities capabilities(ref<const State>) noexcept {
        // Context/window calls alone implement no renderer or lifecycle loop.
        return {};
    }
    [[nodiscard]] static Status redraw(ref<State> state) noexcept;
    [[nodiscard]] static Status finish(ref<State> state) noexcept;
};

static_assert(backend::ContextBackend<Provider>);

} // namespace jl::backend::jni
