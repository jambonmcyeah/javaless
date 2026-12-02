# ARM64 SDK and bootstrap diagnostic APK

Source: [5f2a4365f8b5ff6df3cbe16301116e01f4f54dd3](https://github.com/jambonmcyeah/javaless/commit/5f2a4365f8b5ff6df3cbe16301116e01f4f54dd3)

Built locally with the official Bazel Android SDK/NDK integration. Android 17,
API 37, arm64-v8a. The full build succeeded with cached LLVM/LIEF libraries.

## Downloads

- [Debug APK](apks-debug.apk): debuggable for Android Studio/LLDB.
- [Release-mode APK](apks-release.apk): non-debuggable, also using the public
  Bazel development key; this is a development artifact.
- [Build and verification report](apks-build-report.json)
- [Source identity and checksums](build-info.json)
- [SHA256SUMS](SHA256SUMS)
- [Native libraries](apks-native-libraries.zip)
- [Generated NDK AIDL](apks-generated-aidl.zip)

Debug APK SHA-256: `40d40d5ea70422ac2c5097abdffdf96285df9347073c9fcfe46fa5942df2096d`

## What this build contains

C++23 SDK interfaces and lifecycle code, a separate Android 17 backend, an NDK
hardware-buffer wrapper, and live pre-exec discovery diagnostics. The full SDL3
port is in progress. This build retains the existing native AOT reader pipeline;
the new ELF/LLD reader migration is separate work and is not included here.

The previous phone log stopped before framework-layout discovery. This APK logs
each stage before entering it, with timing fields. It is not yet device-tested;
the launch hang is not claimed fixed.

```powershell
adb install -r .\apks-debug.apk
adb shell am force-stop dev.execapp
adb shell am start -n dev.execapp/android.app.NativeActivity
adb logcat -d -v threadtime -s ExecAppBootstrap:V ExecApp:V AndroidRuntime:E NativeActivity:V linker:E libc:E
```

The stable public Bazel development signer differs from earlier temporary-key
artifacts. Updating a differently signed installation requires uninstalling the
old dev.execapp first; uninstalling removes that installation's app data.

For a backtrace, attach Android Studio's Native Only debugger, pause the process,
and run `thread backtrace all` in its LLDB console.

## Validation

Official SDK signature/ZIP-alignment verification passed for both APKs. Both ELF
files have 16 KiB load alignment. The manifest hasCode=false; there is no DEX or
wrap.sh. The replacement executable's full symbols and dependencies were audited:
LLVM/LIEF, VM/interpreter code and libc++_shared.so are absent. Build checks do not
establish phone launch, rendering, touch or Back handling.
