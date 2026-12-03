# Shared Android support sources

`//third_party/android_support:android_base_support` is the single compiled
libbase support library for the selected AOSP DEX parser and Binder port. Both
consumers depend on this target; neither compiles another copy of its sources
or logging adapter. Public headers use the original `android-base/` paths.

`//third_party/android_support:android_base_result` adds the original libbase
Result, expected, numeric parsing, formatting, and Unix error helpers for the
host AIDL frontend. It depends on the same support library and the separately
pinned BCR fmt 12.0.0 target, matching the fmt version used by Android 17.
The DEX/Binder support target does not gain a fmt dependency.

## Source selection

The original sources are selected from Android 17's libbase revision
`fef4173e19d97cd4b4fc09a06bccbf800d0d3937`. `UPSTREAM.json` records the exact
revision, source URL, byte count, and SHA-256 for each imported file. The
upstream sources and public headers retain their original bytes. The upstream
NOTICE is included.

The closure contains string formatting/manipulation, error text, native file
operations, file-descriptor ownership, boolean parsing, property access, and
thread IDs. File and property functions are required by the original ashmem
implementation; thread IDs are required by Binder's Android OS adapter.
`unique_fd` uses Bionic's real descriptor ownership hooks on Android.

Android property access goes through Bionic's system property APIs. The
unchanged upstream non-Bionic implementation uses its own in-process property
map for host tests. A host property test does not demonstrate access to an
Android property service.

## Logging boundary

`adapters/logging.cpp` is the same selected `LogMessage` and severity
implementation originally used by the DEX package. It emits real diagnostics
through the public NDK log API on Android and stderr on the host. A fatal
`CHECK` still aborts, including when lower-severity output is disabled. It does
not register or replace process-wide libbase/liblog logger or abort callbacks,
initialize ART logging, or install signal handlers. The logger is compiled
once in this shared target; moving it does not add a second definition.

The local adaptation and its origin are separately hashed in `UPSTREAM.json`.
The logging implementation intentionally does not implement the full libbase
logging configuration API.

## Validation and scope

The focused test exercises string helpers, file-descriptor transfer and
closure, complete I/O, upstream host property behavior, thread identity, and
fatal-check behavior in a child process. Source integrity checks use declared
Bazel runfiles paths. Android compile/link checks establish the selected
source closure against the real API 37 NDK; they do not establish device
Binder communication or permissions.

This target has no dependency on DEX, LLVM, Binder services, RPC, TLS, or
BoringSSL. Optional Binder RPC support adds its own dependencies through the
Binder target.
