# Android 17 service-manager wire definitions

These seven AIDL inputs are exact original bytes from frameworks/native commit
`ae266dcb706d083868578cfedce381ef44488a07` (`android-17.0.0_r1`). See
`UPSTREAM.json` for source URLs, per-file SHA-256, and the archive identity.

The import root is `aidl/`. The closure is `IServiceManager`, `IClientCallback`,
`IServiceCallback`, `Service`, `ServiceWithMetadata`, `ServiceDebugInfo`, and
`ConnectionInfo` in `android/os`. `IClientCallback` is required by the wire
interface even though the higher-level LazyServiceRegistrar implementation is
excluded. None of the seven files imports the excluded service APIs or RPC
accessor interface.

Use the selected SDK37 AIDL tool with `--lang=cpp --structured
--min_sdk_version=37 --omit_invocation`. Each input produces a C++ source and
three headers (the real generator also emits Bn/Bp placeholders for structured
parcelables). Declare generated files as build outputs; do not check them in.

The optional native facade is Android-only. Input integrity can be checked on a
host without generating or compiling the Android-specific facade.
