# SDK architecture

The [backend component contracts](BACKEND_CONTRACTS.md) define compile-time
provider composition and exported value types. The shared SDK provides
Android-style C++26 APIs, ownership, configuration, and validation policy.
Concrete backends provide native operations and their exact value types.
[DIRECTORY_LAYOUT.md](DIRECTORY_LAYOUT.md) is the canonical path and namespace
reference.

Stable NDK wrappers are reusable implementations. Android 17 supplies the
version-specific private framework integration and Bundle codec. The JNI adapter
under `tests/backends/jni/` is a test-only legacy implementation of the virtual
Context/Window API; it is not a typed production provider or a post-exec JVM.
The existing Android 17 application dispatch also retains its legacy virtual
interfaces while typed components migrate incrementally.

One `backend::DefaultBackend` composition is selected for each executable or
library. `backend::ndk::NdkBackend` supplies HardwareBuffer, Audio, and Parcel.
`backend::android17::Android17Backend` composes those stable components with the
Bundle value and Android 17 Parcel codec. Neither declares an unimplemented typed
Context alias. Each frontend checks the component it consumes; provider structs
add no runtime object or dispatch table.

| Location | Responsibility | Allowed dependencies |
| --- | --- | --- |
| `include/core/` | Neutral ownership, legacy results, and reusable values in `core`/`core::semantic` | C++26 standard library |
| `include/backend/contracts/` | Portable subsystem and exported-value contracts | C++26 and neutral core |
| `include/sdk/<subsystem>/`, `src/sdk/<subsystem>/` | Frontend lifecycle, canvas, configuration, and policy | Neutral core, contracts, other SDK code, and selected configuration |
| `include/backend/ndk/<subsystem>/`, `src/backend/ndk/<subsystem>/` | Thin stable native API wrappers | Portable contracts and public NDK APIs |
| `include/backend/android17/<subsystem>/` | Public versioned component declarations | Neutral values/contracts and selected concrete operations |
| `src/backend/android17/<subsystem>/bootstrap/` | Pre-exec discovery and native reader compilation | JNI, AOSP DEX, LLVM/LLD, owned Binder samples, private backend types |
| `src/backend/android17/<subsystem>/runtime/` | Framework/Binder integration, application dispatch, input, and graphics | SDK, NDK wrappers, and private Android 17 protocol |
| `src/backend/android17/os/handoff/`, `os/parcel/` | Versioned handoff and Parcel artifact/wire helpers | Private backend contracts; individual files retain their process-phase limits |
| `src/backend/android17/os/protocol/` | AIDL inputs, source snapshots, generated protocol IDs, and locks | Android 17 implementation only |
| `src/backend/common/os/` | Version-independent Parcel operation composition | Existing concrete Parcel operations; no versioned framework assumptions |
| `examples/demo/` | Drawing, input response, and Back policy | SDK |
| `third_party/aosp_binder/`, `third_party/android_support/` | Reusable selected Binder/libutils/libbase port | Native Bazel; optional RPC/TLS; app linkage limited to bootstrap and host tests |
| `tests/backends/jni/` | Legacy reference adapter for Activity/Window/View calls | JNI and a live JVM; excluded from production SDK/APK dependencies |

Contracts have their own portable root. Concrete headers are selected from
named backend roots, including `ndk/`; this supersedes the earlier shared
component-folder organization. A native wrapper cannot import Android 17 private
definitions, and SDK code cannot reach either implementation directly outside
its configuration boundary.

Private Android 17 namespaces follow `backend::android17::<subsystem>::detail`.
Renaming a directory does not make protocol data portable or certify legacy code
as modernized. Shared operation composition under `src/backend/common/os/` has
no provider composition of its own; it currently defines members belonging to
`backend::ndk::os`. The ownership and process-phase rules still apply to each
source and linked target.

The project-owned compiler facades use `<aosp_dex/memory_loader.hpp>` in namespace
`aosp_dex` and `<aosp_binder/android17/kernel_service_manager.hpp>` in namespace
`aosp_binder::android17`. These names identify the existing dependency adapters;
upstream declarations, source locks, and generated interfaces retain their own
conventions. They do not become post-exec SDK dependencies.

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

An application implements `sdk::app::Activity` and calls `sdk::app::run` with an
owned instance. The linked backend supplies the entry point and legacy implementations of
`sdk::content::Context` and `sdk::view::Window`. `ActivitySession` sequences lifecycle transitions and invokes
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
