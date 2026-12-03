#include <backend/contracts/backend.hpp>
#include <backend/ndk/os/looper.hpp>
#include <sdk/os/looper.hpp>

#include <chrono>
#include <concepts>
#include <expected>
#include <type_traits>

// This target uses the actual NDK headers, independently of the host fixture.
static_assert(std::same_as<decltype(&ALooper_prepare), ALooper* (*)(int)>);
static_assert(std::same_as<decltype(&ALooper_pollOnce), int (*)(int, int*, int*, void**)>);
static_assert(std::same_as<decltype(&ALooper_addFd),
    int (*)(ALooper*, int, int, int, ALooper_callbackFunc, void*)>);
static_assert(sizeof(sdk::os::Looper<>) == sizeof(ALooper*));
static_assert(std::is_trivially_copyable_v<sdk::os::Looper<>>);
static_assert(backend::contracts::Backend<backend::DefaultBackend>);

namespace tests {

// Compile every public operation against the real platform declarations. This
// function is never executed by the host or linked into the application.
void compile_looper_surface(int descriptor, void* data) noexcept {
    auto prepared = sdk::os::Looper<>::prepare();
    auto current = sdk::os::Looper<>::current();
    auto retained = current.retain();
    auto registered = current.add_fd(descriptor, 0,
        backend::DefaultBackend::Looper::Events::input(), data);
    auto polled = current.poll_once(std::chrono::milliseconds{0});
    auto awakened = current.wake();
    auto removed = current.remove_fd(descriptor);
    if (retained) {
        auto copied = *retained;
        copied = *retained;
    }
    (void)prepared;
    (void)registered;
    (void)polled;
    (void)awakened;
    (void)removed;
}

} // namespace tests
