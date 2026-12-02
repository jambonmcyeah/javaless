# Selected AOSP Binder and libutils port

This directory builds Android's real C++ `Parcel`, Binder object/reference
handling, kernel Binder transport, and the selected `libutils` implementation
with native Bazel C++ rules. Sources are pinned to **Android 17 r1**. It is an
independently linked library with its own objects, ownership and process state.
Its C++ object layout is **not an ABI for borrowing a platform `AParcel`**.

In the APK, all vendored Binder, libutils and shared libbase code is confined to
the bootstrap process **before `execve`**. The replacement process uses only the
platform NDK Binder implementation. Reusable native targets and host tests do
not change that application boundary.

## Targets and optional RPC

| Target or setting | Contents |
| --- | --- |
| `:libutils` | Actual `RefBase`, smart-pointer support, `String8`/`String16`, Unicode conversion, `Vector`, native threads, clocks and local system-property callbacks. |
| `:memory_support` | Actual native-handle ownership and Android ashmem/memfd implementation; explicit host limitations described below. |
| `:binder_kernel` | `Parcel`, `IBinder`/`BBinder`/`BpBinder`, `IInterface`, `IPCThreadState`, `ProcessState`, generic `IMemory` and its memory helpers. |
| `:binder_services` | Separate Android-only service-manager/FFI/shell-callback facade over genuine generated kernel service-manager bindings. |
| `:parcel`, `:binder_core` | Aliases of the coherent kernel Binder library. |
| `:enable_rpc` | Boolean build setting, **false by default**. Enabling it adds the original RPC session, server, state, raw-socket and TLS implementations, together with BoringSSL. |
| `:source_integrity_test` | Verifies every selected source and local adaptation against `UPSTREAM.json`. |
| `:libutils_test` | Exercises real reference lifetime, UTF conversion, vector mutation and a native pthread. |
| `:rpc_roundtrip_test` | With RPC enabled, tests raw and mutually pinned TLS Binder transactions over preconnected Unix-domain sockets. |

For the optional RPC build:

```sh
bazel build //third_party/aosp_binder:binder_kernel \
  --//third_party/aosp_binder:enable_rpc=true
```

`JAVALESS_BINDER_ENABLE_RPC` is propagated by `CcInfo` to consumers. RPC-specific
fields and entry points in core classes are conditional on the same definition;
the public session/server/raw/TLS headers diagnose disabled use at compile time.
The default source closure contains no RPC session, server, state or transport
objects and does not link BoringSSL. Generic upstream mutex helpers happen to be
named `RpcMutex`; their use by kernel Binder does not enable a network transport.

Use `setupUnixDomainServer`/`setupUnixDomainClient` or the public
`setupPreconnectedClient` for TLS over Unix sockets. The pinned upstream
`setupUnixDomainSocketBootstrapClient` is limited to raw RPC in this port: it
tries to create its selected transport before its shutdown trigger exists,
while the bootstrap server expects raw FD messages; selecting TLS on that
client API crashes. We retain the upstream implementation and do not claim
that unsupported combination works. Upstream's default RPC test matrix also
exercises TLS on the normal Unix-domain listener and uses raw security for the
other socket variants.

The focused test uses `setupPreconnectedClient` and an owned socket pair for the
data connection. It transfers the server endpoint through the bootstrap
server's raw `SCM_RIGHTS` control channel; the actual Binder data connection
performs the selected raw or TLS handshake. This uses the original public APIs
without a new filesystem/network listener or modifications to `RpcSession`.

The optional Android-only service facade is separate from `:binder_kernel`.
It uses generated kernel service-manager bindings and a status-checked kernel
context object, without importing the excluded backend service-routing
infrastructure. Its retained and removed APIs are documented in `SERVICES.md`.

## Safe application boundary

Owned, data-only buffers can be copied into an instance of this library's
`android::Parcel` and decoded with its real scalar and string accessors. The
project reader checks its own required alignment, input extent and framing
contract around those calls. This is the initial parser replacement boundary.

An Android platform `AParcel` remains owned by the platform NDK implementation.
Do not cast it to a private struct, borrow its underlying `android::Parcel` into
this library, or flatten a live Parcel containing Binder objects or file
descriptors. That would break implementation identity and resource ownership.
The public NDK operation `AParcel_marshal` itself rejects object-bearing Parcels;
it is not a way to transfer their object table into this implementation. Existing
live-Parcel NDK and platform graphics paths retain their current ownership.

The DEX-derived Java Parcelable/Bundle schema compiler remains necessary.
`libbinder` knows the native Parcel representation; it does not discover OEM
Java fields or execute arbitrary Java `readFromParcel` methods.

All port symbols are built with hidden visibility. This prevents the selected
`android::` definitions from interposing the separately loaded platform
Binder/ART implementations. Consumers link the static CcInfo target and use its
matching headers and build configuration. A public shared-library ABI is not
provided by this package.

## Selected platform adaptations

The original bytes, upstream URLs and hashes appear in `UPSTREAM.json`.
`patches/selected-port.patch` records each modified imported file. Changes are
limited to the following integration requirements:

- All RPC execution paths, private fields and relevant public entry points are
  compiled only when the RPC setting is enabled. Original enabled code bodies
  are retained. Disabled debug-RPC transactions report `INVALID_OPERATION`.
- The excluded `IResultReceiver` protocol and its convenience shell-command
  entry point are removed. Unsupported shell transactions return
  `UNKNOWN_TRANSACTION`; no success acknowledgement is synthesized.
- System-service PCC auditing and observer dependencies are outside this port.
  The unused service-manager include is removed from the kernel process code.
- The generated aconfig frozen-object-error query is replaced with an explicit
  standalone Android 17 policy: preserve the distinct frozen-object error.
  This is our build policy, not a claim about an observed phone's release flags.
- The OS adapter uses real NDK tracing on Android, `gettid`, close-on-exec FD
  duplication and the selected library's actual registered property callbacks.
  Host tracing is unavailable. Cross-namespace forwarding into a second
  platform `libutils.so` is removed.
- Android logging uses the NDK logger and upstream Binder SDK logging macros.
  Host logging writes to stderr. Fatal checks still abort. Unused upstream host
  logger-setter no-op functions are removed; the port does not install an ART or
  process-wide logger. The one `IMemory` private event-log call carries no extra
  payload and is routed through the same SDK diagnostic with its tag/subtag.
- GCC receives an annotation-only nullability compatibility spelling in
  `Threads.cpp`. `RefBase` uses the installed header path for its optional
  call-stack helper. A missing standard `<cstring>` include is supplied.

The new adapter implementations are `noexcept`. Their signatures implement
upstream `OS.h`/logging contracts, so native `status_t` and C logging return types
are preserved at that compatibility boundary. The project-facing C++ SDK uses
`std::expected` for fallible APIs. A callback or upstream implementation that
unexpectedly throws through the property-callback ABI terminates, as documented
at the adapter; no exception is allowed to escape it.

On Linux hosts, upstream ashmem allocation uses a real temporary file. This
cannot enforce Android ashmem protection or pinning semantics. Those host
operations return `ENOTSUP`, replacing upstream's unconditional-success host
fallbacks. Android compiles the genuine ashmem/memfd source, including its
platform capability and SDK checks. There are no Binder service or transport
success stubs.

The user-requested service-specific exclusions are intentionally absent:
activity-manager, battery/process/permission/result-receiver/UID-observer
implementations, `BackendUnifiedServiceManager`, `ServiceManagerHost`, lazy
service registration, `servicedispatcher`, their excluded headers, and the
activity/battery/process/RPC-unstable include trees. `IInterface`, `IMemory`,
`IServiceManager`, `IServiceManagerFFI` and `IShellCallback` were explicitly
retained by the user. Android.bp files are not vendored; Bazel owns this build.

## Upstream revisions and licenses

| Project | Android 17 r1 revision | Selected material |
| --- | --- | --- |
| [frameworks/native](https://android.googlesource.com/platform/frameworks/native/+/ae266dcb706d083868578cfedce381ef44488a07/) | `ae266dcb706d083868578cfedce381ef44488a07` | Binder implementation, headers and SDK logging declarations. |
| [system/core](https://android.googlesource.com/platform/system/core/+/545d2487e38192a2ce25040897ced877cf6b4f53/) | `545d2487e38192a2ce25040897ced877cf6b4f53` | Selected libutils, libcutils and system headers. |
| [bionic](https://android.googlesource.com/platform/bionic/+/06356e41c5ed7b12220b24c05ba4fdb873b126a7/) | `06356e41c5ed7b12220b24c05ba4fdb873b126a7` | Cleaned Binder kernel UAPI header, needed for matching Android 17 flags on hosts. |
| [external/kernel-headers](https://android.googlesource.com/platform/external/kernel-headers/+/68a96878f2ce5dd13f49c366bb9dabe48975e2ad/) | `68a96878f2ce5dd13f49c366bb9dabe48975e2ad` | Original Binder UAPI copyright/SPDX notice and GPL license text. |

The shared libbase implementation is supplied once by
`//third_party/android_support:android_base_support`, at its separately recorded
matching AOSP revision. DEX and Binder do not compile duplicate logging or string
implementations.

Most selected sources are Apache-2.0; original notices are retained. The Binder
kernel UAPI carries `GPL-2.0 WITH Linux-syscall-note`, preserved with the original
header notice, GPL text and syscall exception under `licenses/`. Refer to the
individual file notices and `NOTICE` rather than treating the entire package as
having a single license.

## Evidence and limits

The selected default source closure has been compiled with host GCC C++23 at
`-O0` and with the real NDK 30 ARM64/API 37 compiler. Both full archive sets link
with `--whole-archive` and `--no-undefined`, so discarded sections cannot hide
missing RPC implementations. The Android link also succeeds with static libc++
and only NDK/system dynamic dependencies. The focused libutils host test passes
14 checks. The owned Parcel reader has its own real-writer fixtures.

The optional native Bazel host build compiles and links the actual RPC sources
with BoringSSL `0.20261105.0`. Its focused test passes both a raw-socket Binder
transaction and a TLS Binder transaction whose client and server pin each
other's independently generated certificate. Both use remote `BpBinder` objects
over preconnected Unix sockets. All eight RPC/TLS source units also pass an
ARM64/API 37 syntax check with the actual BoringSSL headers; that check alone is
not an Android TLS library link or an on-device execution result.

These checks do not prove access to a phone's Binder driver, arbitrary system
services, all OEM builds, or live platform Parcel interchange. The host data-only
tests intentionally do not initialize `/dev/binder`. Android RPC/TLS execution
and service-facade verification remain separate build/test gates; report their
actual outcomes rather than inferring them from the host tests or default
kernel compilation.
