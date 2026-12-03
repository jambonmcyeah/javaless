# Optional Android 17 service facade

`binder_services` is an Android-only addition to the kernel Binder library.
The default `binder_kernel` target does not compile these service sources.
This facade remains kernel-only when the independent RPC/TLS build flag is on.
The project helper is declared in
`<aosp_binder/android17/kernel_service_manager.hpp>` under
`aosp_binder::android17`; upstream Binder declarations retain their namespaces.

The retained sources are `IServiceManager.cpp`, `IServiceManagerFFI.cpp`, and
`IShellCallback.cpp`, with their headers. The service-manager facade and FFI
obtain the generated `android::os::IServiceManager` interface from the real
`ProcessState` kernel context object. No service object or successful service
result is fabricated. An already configured Binder/BinderFS driver is honored.
The project `connect_kernel_service_manager()` helper returns `std::expected`
with `NO_INIT`, `DEAD_OBJECT`, or `BAD_TYPE` for the corresponding setup failure;
it also propagates the native status of a failed context-object ping. It requires
a successful kernel transaction before returning the interface. This does not
guarantee that the service manager remains alive after the call. Unexpected
dependency exceptions and upstream fatal checks remain fatal at this `noexcept`
boundary.
The legacy default accessor preserves its singleton behavior and returns null
if its initial kernel connection fails. Configure the Binder driver before its
first call. Callers configure and start their own Binder thread pool before
using notification-based waits.

## Retained behavior

Real kernel transactions provide service lookup, registration, enumeration,
notifications, declaration metadata, updatable-APEX metadata, connection
metadata, debug information, and service-manager access checks. Asking for
connection metadata does not create an RPC transport. Existing upstream legacy
return conventions (`status_t`, null Binder, empty collection, optional values)
remain in these third-party interfaces. The deprecated polling lookup and the
notification-based wait retain their upstream behavior. Registered local
callbacks and Binder identities are passed through to the generated interface.

`getService2`/`checkService2` statuses and union tags are checked before extracting
metadata. An RPC-accessor union result is explicitly unsupported by this kernel
facade. No excluded backend is reintroduced to resolve it. The former boot-status
cache is now atomic, and it reads through the shared original libbase property
API instead of importing a separate libcutils property implementation.

## Removed APIs

The selected header and source omit these functions and types; they are not
provided as no-op or success-returning replacements:

- `checkCallingPermission` (both overloads) and `checkPermission`, which require
  the excluded `IPermissionController` client.
- `openDeclaredPassthroughHal`, which requires platform APEX/VNDK library loaders.
- `enableAddServiceCache`, the excluded backend's test-only caching control.
- `IServiceManagerUnitTestHelper.h` and its AIDL-shim factory.
- RPC accessor provider types and `addAccessorProvider`,
  `removeAccessorProvider`, `createAccessor`, `validateAccessor`, and
  `delegateAccessor`; internal injected-accessor enumeration is also omitted.
- `RpcDelegateServiceManagerOptions` and `createRpcDelegateServiceManager`, which
  require the excluded host delegation backend.

`BackendUnifiedServiceManager` and `ServiceManagerHost` are not dependencies.
`IShellCallback` itself is retained unchanged; this does not restore the excluded
`IResultReceiver` command-dispatch helpers.

## Exact AIDL and helper inputs

The seven original wire definitions are in
`src/backend/android17/os/protocol/binder_services/aidl/android/os/`:
`IServiceManager`, `IClientCallback`, `IServiceCallback`, `Service`,
`ServiceWithMetadata`, `ServiceDebugInfo`, and `ConnectionInfo`.
Their independent `UPSTREAM.json` records exact pinned bytes. Generate them with
the selected SDK's `aidl --lang=cpp --structured --min_sdk_version=37` and declare
all actual imports. Generated source is never checked in or edited.
The selected SDK's existing `aidl_cpp_headers` supplies `binder_to_string.h` and
other standard generated-code helpers. The additional original AOSP `Enums.h`
and `Delegate.h` are required by generated enum/delegator declarations; they
introduce no service backend implementation.

The selected SDK37 native-C++ union generator supplies a no-op non-Bionic
assertion fallback. Therefore this optional generated facade is Android-only;
no host assertion rewrite or fake Bionic define is used. Host Binder/owned-Parcel
tests remain independent of service AIDL and the Android SDK.

## Validation and provenance

Real SDK37 generation succeeded for all seven definitions. All eleven retained,
project-adapter, and generated C++ units compiled against the real NDK30 ARM64
API37 toolchain and linked together with the genuine core and shared libbase
archives under `--whole-archive --no-undefined`. This establishes the complete
Android native link closure; it does not prove live service-manager permissions,
notifications, or Binder driver behavior on a device.

`services.UPSTREAM.json` records original and adapted hashes;
`patches/kernel-service-facade.patch` documents the changes. The local liblog
compatibility adjustment only undefines syslog's conflicting `LOG_INFO` integer
after the SDK helper includes; real logging and fatal checks remain active.
