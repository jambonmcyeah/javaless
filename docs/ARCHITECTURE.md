# SDK architecture

The additive [backend component contracts](BACKEND_CONTRACTS.md) define the new
compile-time provider composition and neutral semantic domains. Their contract
target is available before the component implementations migrate; the existing
application dispatch described below retains its current behavior.

The SDK has **two logical layers**. The frontend is shared across Android
versions: familiar Android-style C++26 APIs, common behavior, ownership, typed
errors, and wrappers around stable NDK APIs. The backend is kept lean and owns
only version-specific discovery, private protocols, wire schemas, and platform
adaptation. **Android 17 is the only implemented backend for now.** Later Android
versions should implement the same narrow frontend/backend contract while
reusing frontend behavior; version switches do not belong throughout the API.

Application policy belongs to the example or SDK consumer. Portable frontend
code can be tested without Android; its stable NDK wrappers use the Android
toolchain while remaining shared across OS versions. These are portions of one
frontend, not separate logical SDK layers. Bootstrap and post-exec execution
are a separate dependency/lifetime constraint within this architecture.

| Location | Responsibility | Allowed dependencies |
| --- | --- | --- |
| `include/javaless/` excluding `ndk/` | Shared frontend: public value types, activity/context/window contracts, typed errors, events, capabilities | C++26 standard library and other portable SDK headers |
| `src/sdk/` | Shared frontend: lifecycle sequencing, canvas operations and common policies | Portable public SDK and standard library |
| `include/javaless/ndk/`, `src/platform/ndk/` | Shared frontend: C++ ownership and errors around stable native Android APIs | Portable SDK, public NDK headers and native libraries |
| `src/platform/android17/bootstrap/` | Android 17 backend: installed framework discovery and native Parcel reader compilation before exec | JNI, AOSP DEX, LLVM, LLD, owned Binder sample readers, backend common types |
| `src/platform/android17/common/` | Existing private framework types, handoff and Parcel helpers | Backend-local contracts; select files are bootstrap-only |
| `src/platform/android17/runtime/` | Framework/Binder integration, input transport, application dispatch, graphics adapter | Portable SDK, NDK wrappers, private Android 17 protocol |
| `src/platform/android17/protocol/` | AIDL inputs, source snapshots, protocol IDs, locked platform evidence | Android 17 backend only |
| `examples/demo/` | Application drawing, input response and Back policy | Portable SDK |
| `third_party/aosp_binder/`, `third_party/android_support/` | Reusable selected AOSP Binder/libutils/libbase port, independent of the SDK frontend | Native Bazel, optional RPC/TLS; app usage limited to bootstrap and host tests |
| `tests/backends/jni/` | Test-only reference backend calling Java Activity/Window/View APIs through the shared frontend contracts | JNI and a live JVM; excluded from production SDK/APK dependencies |

The `common/` directory remains inside the Android 17 boundary deliberately. Its
existing structures still express framework wire and discovery assumptions.
Reusable code can be promoted after its contract is independent of those
assumptions; a directory rename alone does not establish portability.
Move genuinely shared behavior out of the version backend as it is touched.
Keep protocol snapshots and version-specific platform assumptions in the
backend, and share reusable compiler/dependency machinery without making it a
post-exec frontend dependency.

Frontend operations return `std::expected<T, E>` for recoverable errors. Use a
domain error type, or `std::variant<...>` when several distinct error types are
possible. New functions are `noexcept`; exceptions are not the API's failure
channel. See [CODE_STANDARDS.md](CODE_STANDARDS.md) for incremental migration.

## Process phases

Android loads the small native bootstrap while its original framework process
and JNI environment are still available. Bootstrap examines the installed
framework, uses selected AOSP libdexfile code to verify and read DEX, resolves relevant runtime values through JNI,
and uses LLVM to emit position-independent native Parcel readers. Embedded LLD
links each reader into an ELF shared library against the selected NDK's actual
`libbinder_ndk.so` link stub. The stub supplies link-time symbols only; Android
resolves the dependency to its public platform library when loading the result.
Bootstrap seals each generated library in a memfd and validates that same file
against actual writer samples before preparing the handoff and calling `execve`.
Those owned, object-free samples are decoded with the vendored AOSP Parcel
implementation. The same port supports host tests. No platform-owned `AParcel`
is reinterpreted as one of the vendored C++ objects.

The replacement executable obtains its own address space and rebuilds native
handles. It loads the inherited sealed libraries with `android_dlopen_ext` and
`ANDROID_DLEXT_USE_LIBRARY_FD`, then resolves a versioned native entrypoint.
Generated scalar reads call public `AParcel` functions directly; bounded
compound operations receive a fresh helper table. The executable does not load
AOSP DEX, LLVM, LLD, vendored Binder/libutils/libbase, a JVM, or an IR interpreter.
The post-exec SDK's dependency target is project code plus libc++ and Android
system/NDK services, with no extra bundled or statically absorbed third-party
libraries. The ELF audit rejects compiler/VM and vendored Binder/support symbols
in this replacement executable. Generated readers permit only the platform
`libbinder_ndk.so` as a linked dependency.

The existing Android 17 graphics adapter explicitly loads the phone's
`libgui.so` and `libutils.so`, and uses private platform SurfaceControl/Parcel
interfaces. Service discovery and thread-pool setup also use platform exports
from the phone's `libbinder_ndk.so`. These are OS-supplied dependencies with
version-specific compatibility limits, not copies of our vendored port and
not all public NDK APIs. The NDK library's own internal system dependencies do
not imply that our implementation was retained across exec.

The host uses matching installed LLVM and LLD to run compiler and framework-corpus
tests. Their versions, headers, libraries, and tools are identified independently of the
pinned Android LLVM build. Native instructions emitted by a host test target the
host architecture; they are not ARM64 test results. Host source inspection also
cannot resolve arbitrary OEM framework runtime behavior. Device bootstrap still
performs the authoritative JNI and Parcel writer validation.

## Application dispatch

An application implements `jl::app::Activity` and calls `app::run` with an
owned instance. The linked backend supplies the entry point, `content::Context`,
and `view::Window`. `ActivitySession` sequences lifecycle transitions and invokes
callbacks serially. It rejects callback re-entry and invalid transitions. Each
completed transition updates state; an error retains the last completed state,
including during multi-step stop or destroy operations.

`Window::redraw` requests a frame after the current callback, and requests may
coalesce. Drawing receives a borrowed RGBA8888 `Canvas` backed by a mapped native
buffer. The callback must not retain it. The NDK buffer wrapper owns allocation,
mapping, and unlock/fence transfer. The example selects colors and handles taps;
the Android backend contains no demo drawing policy.

The initial public input model exposes only the fields already supported by the
experiment. It is not the final SDL input model. Multi-pointer history, device
identity, mouse capture, text composition, controllers, and the other native
subsystems remain requirements in [SDL3_PORT.md](SDL3_PORT.md).

## Extending the SDK

Start with the user-visible operation and its ownership, errors, callback thread,
and asynchronous completion rules. Use an existing public NDK API through a C++
wrapper when it supplies a usable native path. Add a versioned Binder adapter
when the operation has no usable public native API. Neither public interfaces
nor portable implementation code may learn a manufacturer's Parcel offsets.

A real native-window producer is a prerequisite for SDL EGL/Vulkan rendering.
The existing software-written hardware-buffer surface is not that producer.
Likewise, the full SDL3 goal includes audio, capture, camera, IME, controllers,
HID, haptics, sensors, storage/providers, permissions, clipboard, and platform
events. Implementing the lifecycle foundation does not mark these services done.
