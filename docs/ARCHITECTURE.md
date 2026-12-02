# SDK architecture

The SDK has **two logical layers**. The shared frontend exposes Android-style
C++23 APIs in `jl`, with ownership, typed errors, and common lifecycle policy.
Backend implementations perform the Android operations. NDK wrappers and the
JNI reference implementation are version-independent backends. Private Binder
protocols, framework discovery, and platform ABI adaptation are version-specific
backends. **Android 17 is the only private-framework backend implemented now.**

Frontend types use `T = Backend`, where one common `using Backend = ...` selects
the provider composition for an executable or library. Consumed concepts check
the backend operations, associated types, exact results, and `noexcept`.
The frontend calls the selected policy directly. There is no runtime backend
selector or virtual Context/Window interface. The contracts and composition
examples are in [BACKEND_CONTRACT.md](BACKEND_CONTRACT.md).

The SDK primarily wraps Android facilities. The software demo implements its
own pixel drawing outside the SDK; there is no handwritten SDK Canvas. The SDK
owns native resources and delivers borrowed mapped pixels, dimensions, and
stride for the duration of a frame callback. Application policy and algorithms
belong to consumers. Bootstrap versus post-exec execution is a separate
resource lifetime and dependency constraint within this architecture.

| Location | Responsibility | Allowed dependencies |
| --- | --- | --- |
| `include/javaless/{app,content,graphics,os,view}/`, `core/error.hpp` | Shared frontend templates, values, errors, ownership and lifecycle policy | Standard library, neutral core/contracts and the selected provider alias |
| `include/javaless/core/` except `error.hpp` | Neutral reference and semantic utilities | Standard library; no concrete backend or frontend domain |
| `include/javaless/backend/*.hpp` | Consumed concepts and the configuration include | Neutral core; only `selected.hpp` selects an implementation |
| `include/javaless/backend/ndk/`, `src/platform/ndk/` | NDK resources, Parcel operations and native interop | Neutral types, public NDK headers and platform libraries |
| `include/javaless/backend/android17/` | Android 17 provider composition, cached state and direct operations | Neutral contracts and NDK components |
| `include/javaless/backend/jni/`, `src/platform/jni/` | JNI reference backend | Neutral contracts and JNI; excluded from the post-exec APK |
| `src/platform/android17/bootstrap/` | Installed-framework discovery and native reader compilation before exec | JNI, AOSP DEX, LLVM, LLD, NDK Parcel owners and backend common types |
| `src/platform/android17/common/` | Private framework types, handoff, compiled-reader metadata and compound wire helpers | Backend-local contracts; select files are bootstrap-only |
| `src/platform/android17/runtime/` | Private Binder calls, input transport and graphics mechanics | Backend types, NDK components and Android 17 protocol |
| `src/platform/android17/protocol/` | AIDL inputs, source snapshots, transaction IDs and locked evidence | Android 17 backend only |
| `include/javaless/integration/`, `src/integration/android17/` | Explicit composition, application dispatch and callback/domain conversion | Both layers at this boundary |
| `examples/demo/` | Application drawing, input response and Back policy | Frontend APIs and the selected composition |
| `third_party/aosp_binder/`, `third_party/android_support/` | Reusable selected AOSP Binder/libutils/libbase port | Native Bazel, optional RPC/TLS; app usage limited to bootstrap and host tests |
| `tests/backends/jni/` | JVM fixture and integration harness | JNI backend and frontend composition; Java fixture classes are test inputs |

The `common/` directory remains inside the Android 17 boundary because its
structures express private wire and discovery assumptions. Reusable mechanics
such as NDK Parcel reads live in the shared backend. A directory rename alone
does not establish portability. Existing exception-based runtime code remains
incremental migration work; new interfaces use the nonthrowing contracts below.

## Types, ownership and composition

Frontend operations return `std::expected<T, E>` for recoverable errors. Use a
domain error type, or `std::variant<...>` when several distinct error types are
possible. New functions are `noexcept`. See [CODE_STANDARDS.md](CODE_STANDARDS.md).

Frontend and backend domain types are distinct, even when a neutral template
generates their identical representations. Closed code classes expose named
`static constexpr` factories and equality; their private discriminants have no
fixed numeric API. Compile-time proofs permit identity conversions for matching
semantic names. Native/JNI values obtained at runtime are translated in the
backend and retained as useful diagnostics. Mapping functions stay small and
inline; moving a string-bearing error can still require bookkeeping.

`ref<T>` stores an ordinary reference for data objects and composite mappings.
Audited single-resource owners instead use a destructor-suppressed union facade.
Both the frontend and contained backend owner carry `[[clang::trivial_abi]]`, so
a resource borrow can use the native pointer/descriptor calling convention.
Borrowing never acquires or releases a resource. Small header-visible forwarding
uses direct `[[clang::always_inline]]` where useful. Cross-file native leaves
need LTO for cross-file inlining. Assembly probes cover both supported Android
ABIs; pointer-sized storage alone is not evidence of a direct register ABI.

The Bazel `sdk` target contains generic frontend templates. `sdk_android17` and
`sdk_jni` each add one configuration header and its backend dependencies. Test
composition supplies a separate fake provider. Every translation unit in an
artifact must use the same configuration; combining provider configurations is
not a supported runtime selection mechanism. Compile separate artifacts when
multiple concrete backends are needed.

## Process phases

Android loads the native bootstrap while its original framework process and JNI
environment remain available. Bootstrap examines the installed framework, uses
selected AOSP libdexfile code to verify/read DEX, and resolves relevant runtime
values through JNI. LLVM emits position-independent native Parcel readers.
Embedded LLD links each reader into an ELF shared library against the selected
NDK's real `libbinder_ndk.so` link stub. The stub supplies link-time symbols;
Android resolves the dependency to its platform library when loading the result.
Bootstrap seals each generated library in a memfd and validates that same file
against actual writer samples before preparing the handoff and calling `execve`.

Owned, object-free samples are imported with `AParcel_unmarshal` and read through
the shared NDK Parcel adapter. Reference interpretation and generated code use
the same NDK-owned sample with explicit cursor bounds. The handwritten memory
decoder and separate owned Binder reader have been removed. Host adapter tests
delegate the NDK-shaped API to genuine vendored AOSP Parcel code. No
platform-owned `AParcel` is reinterpreted as a vendored C++ object.

The replacement executable obtains its own address space and rebuilds native
handles. It loads the inherited sealed libraries with `android_dlopen_ext` and
`ANDROID_DLEXT_USE_LIBRARY_FD`, then resolves a versioned native entrypoint.
Generated scalar reads call public `AParcel` functions directly; bounded
compound operations receive a fresh helper table. The executable does not load
AOSP DEX, LLVM, LLD, vendored Binder/libutils/libbase, a JVM, or an IR interpreter.
Its dependency target is project code, libc++, and Android system/NDK services,
with no extra bundled or statically absorbed third-party libraries. The ELF
audit rejects compiler/VM and vendored Binder/support symbols. Generated readers
permit only platform `libbinder_ndk.so` as a linked dependency.

The existing Android 17 graphics adapter explicitly loads the phone's
`libgui.so` and `libutils.so`, and uses private SurfaceControl/Parcel interfaces.
Service discovery and thread-pool setup also use platform exports from the
phone's `libbinder_ndk.so`. These are OS-supplied dependencies with
version-specific compatibility limits, not copies of the vendored port and not
all public NDK APIs. The NDK library's internal dependencies do not imply that
our implementation was retained across exec.

The host compiler is Clang with a C++23 standard library. Matching installed
LLVM and LLD 17 supply compiler-library and framework-corpus tests; the host
compiler executable is independent of that library version. Their versions and
inputs are recorded separately from the pinned Android LLVM source build.
Host-emitted code targets the host architecture. Host tests do not establish
arbitrary OEM compatibility or Android device behavior. Device bootstrap still
performs authoritative JNI and Parcel writer validation.

## Application dispatch

An application implements `jl::app::Activity<>` and calls `app::run` with an
owned instance. Explicit integration composes the selected backend state with
`content::Context<>` and `view::Window<>`. `ActivitySession<>` sequences lifecycle
transitions and invokes callbacks serially. It rejects callback re-entry and
invalid transitions. A completed transition updates state; an error retains the
last completed state, including during multi-step stop or destroy operations.

`Window<>::redraw` requests a frame after the current callback, and requests may
coalesce. Drawing receives a borrowed RGBA8888 pixel span, a frontend extent,
and row stride. The callback must not retain the span. The NDK buffer wrapper
owns allocation, mapping, and unlock/fence transfer. Integration translates
backend frame metadata and callback errors. Backend graphics code never sees a
frontend drawing object; the example selects colors and draws its own pixels.

The initial input model exposes only fields supported by the experiment. It is
not the final SDL input model. Multi-pointer history, device identity, mouse
capture, text composition, controllers, and the remaining native subsystems are
requirements in [SDL3_PORT.md](SDL3_PORT.md).

## Extending the SDK

Start with the Android operation and its ownership, typed failures, callback
thread, and asynchronous completion rules. Use an existing public NDK API when
it supplies a usable native path. Add a versioned Binder adapter when it does
not. Generic frontend code must not learn manufacturer Parcel offsets or private
protocol definitions, and an unimplemented system operation must not report
success.

A real native-window producer remains a prerequisite for SDL EGL/Vulkan
rendering. The software-written hardware-buffer surface is not that producer.
The full SDL3 goal also includes audio, capture, camera, IME, controllers, HID,
haptics, sensors, storage/providers, permissions, clipboard, and platform events.
The lifecycle foundation does not mark those services implemented.
