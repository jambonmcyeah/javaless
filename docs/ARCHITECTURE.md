# SDK architecture

The project has a portable C++23 SDK, reusable wrappers around stable Android
NDK APIs, and a versioned Android framework backend. Application policy belongs
to the example or SDK consumer. Bootstrap compilation remains a separate process
phase from the replacement native runtime.

| Location | Responsibility | Allowed dependencies |
| --- | --- | --- |
| `include/javaless/` excluding `ndk/` | Public value types, activity/context/window contracts, errors, events, capabilities | C++23 standard library and other portable SDK headers |
| `src/sdk/` | Portable lifecycle sequencing, canvas operations, future platform-independent policies | Portable public SDK and standard library |
| `include/javaless/ndk/`, `src/platform/ndk/` | C++ ownership and errors around stable native Android APIs | Portable SDK, public NDK headers and native libraries |
| `src/platform/android17/bootstrap/` | Installed framework discovery and native Parcel reader compilation before exec | JNI, AOSP DEX, LLVM, LLD, backend common types |
| `src/platform/android17/common/` | Existing private framework types, handoff and Parcel helpers | Backend-local contracts; select files are bootstrap-only |
| `src/platform/android17/runtime/` | Framework/Binder integration, input transport, application dispatch, graphics adapter | Portable SDK, NDK wrappers, private Android 17 protocol |
| `src/platform/android17/protocol/` | AIDL inputs, source snapshots, protocol IDs, locked platform evidence | Android 17 backend only |
| `examples/demo/` | Application drawing, input response and Back policy | Portable SDK |

The `common/` directory remains inside the Android 17 boundary deliberately. Its
existing structures still express framework wire and discovery assumptions.
Reusable code can be promoted after its contract is independent of those
assumptions; a directory rename alone does not establish portability.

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

The replacement executable obtains its own address space and rebuilds native
handles. It loads the inherited sealed libraries with `android_dlopen_ext` and
`ANDROID_DLEXT_USE_LIBRARY_FD`, then resolves a versioned native entrypoint.
Generated scalar reads call public `AParcel` functions directly; bounded
compound operations receive a fresh helper table. The executable does not load
AOSP DEX, LLVM, LLD, a JVM, or an IR interpreter. Public NDK
libraries are normal native runtime dependencies. The ELF audit rejects compiler
and VM dependencies/symbols in this replacement executable.

The host uses matching installed LLVM and LLD to run compiler and framework-corpus
tests. Their versions, headers, libraries, and tools are identified independently of the
pinned Android LLVM build. Native instructions emitted by a host test target the
host architecture; they are not ARM64 test results. Host source inspection also
cannot resolve arbitrary OEM framework runtime behavior. Device bootstrap still
performs the authoritative JNI and Parcel writer validation.

## Application dispatch

An application implements `javaless::app::Activity` and calls `app::run` with an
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
