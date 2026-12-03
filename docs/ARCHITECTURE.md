# SDK architecture

The additive [backend component contracts](BACKEND_CONTRACTS.md) define the new
compile-time provider composition and exported value types. Their contract
target is available before the component implementations migrate; the existing
application dispatch described below retains its current behavior.

The SDK has a shared frontend and compile-time-selected backends. The frontend
provides Android-style C++26 APIs, common behavior, ownership, and policies.
Stable NDK wrappers are reusable backend implementations; Android 17's private
discovery, protocols, and adaptation remain version-specific backend code.
JNI is another version-independent backend option, with further work remaining
lower priority. Android 17 is the only implemented private framework integration.

Application policy belongs to the example or SDK consumer. Portable frontend
code consumes neutral contracts; the selected backend owns native dependencies.
One provider composition is selected for each executable or library. Its
components may export the public value and error types directly, while private
types are adapted internally. Bootstrap and post-exec execution remain a
separate dependency/lifetime constraint. Legacy callers migrate incrementally.

| Location | Responsibility | Allowed dependencies |
| --- | --- | --- |
| `include/javaless/` excluding `backend/` and legacy `ndk/` | Shared frontend and neutral core: public APIs, ownership and policies | C++26, neutral contracts and the single selected configuration boundary |
| `include/javaless/backend/*.hpp`, `include/javaless/backend/<component>/contracts.hpp` | Neutral component and exported-value contracts | C++26 standard library and neutral core |
| `src/sdk/` | Shared frontend: lifecycle sequencing, canvas operations and common policies | Portable public SDK and standard library |
| Explicit concrete headers under `include/javaless/backend/<component>/`, such as `audio/audio.hpp`; `src/platform/ndk/` | Reusable backend: C++ views and ownership around stable native Android APIs | Neutral contracts, public NDK headers and native libraries |
| `src/platform/android17/bootstrap/` | Android 17 backend: installed framework discovery and native Parcel reader compilation before exec | JNI, AOSP DEX, LLVM, LLD, owned Binder sample readers, backend common types |
| `src/platform/android17/common/` | Existing private framework types, handoff and Parcel helpers | Backend-local contracts; select files are bootstrap-only |
| `src/platform/android17/runtime/` | Framework/Binder integration, input transport, application dispatch, graphics adapter | Portable SDK, NDK wrappers, private Android 17 protocol |
| `src/platform/android17/protocol/` | AIDL inputs, source snapshots, protocol IDs, locked platform evidence | Android 17 backend only |
| `examples/demo/` | Application drawing, input response and Back policy | Portable SDK |
| `third_party/aosp_binder/`, `third_party/android_support/` | Reusable selected AOSP Binder/libutils/libbase port, independent of the SDK frontend | Native Bazel, optional RPC/TLS; app usage limited to bootstrap and host tests |
| `tests/backends/jni/` | Test-only reference backend calling Java Activity/Window/View APIs through the shared frontend contracts | JNI and a live JVM; excluded from production SDK/APK dependencies |

Neutral contracts and concrete wrappers share component folders without sharing
permission to use platform APIs. The boundary guard identifies concrete headers
explicitly; a neighboring `contracts.hpp` remains portable. Physical header
organization does not change the implementation's C++ namespace or its native
API provenance.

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
