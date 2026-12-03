# javaless — C++23 Android SDK and exec / Binder experiment

A deliberately version-specific C++ Android app. It replaces its process image
with a native executable, implements its own application-thread Binder endpoint,
creates a WindowManager window, displays a hardware buffer, and handles touch
and Back without starting a Java VM after exec.

The project is now being organized as a **C++23 SDK** with Android-like domains,
explicit ownership, and `std::expected` errors. The first portable pieces are
activity lifecycle sequencing, context/window contracts, typed input events,
and native buffer ownership. The demo lives in `examples/demo/`; its drawing
and touch policy are separate from the Android backend. Stable hardware-buffer
APIs have an owning C++ NDK wrapper.

The target scope is a **full native SDL3 port**, including graphics, audio and
capture, camera, IME, controllers/HID/haptics, sensors, storage/providers,
permissions, clipboard, and system events. That port is not implemented yet.
[docs/SDL3_PORT.md](docs/SDL3_PORT.md) defines the complete acceptance matrix and
current gaps. In particular, the existing software surface is not an
EGL/Vulkan-capable `ANativeWindow` producer.

The repository's required standards are in [AGENTS.md](AGENTS.md) and
[docs/CODE_STANDARDS.md](docs/CODE_STANDARDS.md). The portable SDK uses
`jl::*` templates under `include/javaless/`. One `using DefaultBackend = ...`
selects their default provider composition, validated by `jl::backend::Backend`.
Stable NDK wrappers are backend implementations in
`include/javaless/backend/ndk/` and `src/platform/ndk/`; Android 17 private framework code
and source snapshots are isolated under `src/platform/android17/`.
See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for dependency and process boundaries.
The consumed concepts and compile-time composition API are documented in
[docs/BACKEND_CONTRACT.md](docs/BACKEND_CONTRACT.md). Project code requires
Clang and uses its ABI/inlining attributes directly. The SDK wraps Android
facilities; the demonstration's software drawing remains application code.

**The archived x86_64 APK variants passed a real Android 17 emulator run:** launch,
visible teal rectangle and white cross, touch to purple, second touch back to
teal, and Back followed by a clean native process exit. The release experiment
also preserved its PID and start sequence across exec and recreated its activity
through Binder in that same process. See [VALIDATION.md](VALIDATION.md) for the
exact build, hashes, screenshots, logs, and limits of the evidence. Those APKs
predate the adaptive reader work below; their results do not validate the new
AOSP DEX/LLVM bootstrap on another device.

## Artifacts and scope

### Device-derived native Parcel readers

Both newly built variants now enter through the platform's NativeActivity.
Before `execve`, the C++ bootstrap uses selected AOSP libdexfile code to verify and inspect the installed framework's
DEX reader methods, follows supported control flow and concrete helper calls,
and uses LLVM plus embedded LLD to compile and link the extracted Parcel operations for
the APK's architecture. The initial adaptive payloads are `ApplicationInfo`
and `Configuration`, including their relevant superclass/nested readers.

The bootstrap compares actual, default, and copy objects' public Parcel writer
output against both its bounded reference reader and the generated native
function. Unknown reachable operations, unavailable framework bytecode, or
different per-instance schemas stop discovery before exec with a named error.
There are no manufacturer-name or build-fingerprint schema switches.

Handoff v5 carries metadata and the descriptors of two sealed ELF libraries.
The replacement process loads the exact files validated before exec with
`android_dlopen_ext` and `ANDROID_DLEXT_USE_LIBRARY_FD`. Generated scalar reads
call public NDK `AParcel` functions directly; compound wire operations use
fresh pointers to bounded C++ helpers. **AOSP DEX, LLVM, LLD, JNI, and the reference
interpreter are bootstrap-only; there is no WASM or other added execution engine
after exec.** See [DEVICE_LAYOUTS.md](DEVICE_LAYOUTS.md) for the ABI, validation,
diagnosis, and remaining compatibility limits.

Builds and APK downloads are published through the repository's
[GitHub Actions workflow](https://github.com/jambonmcyeah/javaless/actions/workflows/ci.yml).
Choose a successful run's `android17-arm64-v8a` artifact for an ARM64 phone or
`android17-x86_64` for a native x86_64 emulator. The heavy dependency and Android
builds run in CI; see [.github/CI.md](.github/CI.md).

### Version 0.2: capture the installed framework's transaction IDs

A physical Nothing phone reached the ARM64 executable, but the original pinned
`attachApplication` code dispatched to `unbroadcastIntent`. Version 0.2 reads
28 named `Stub.TRANSACTION_*` fields and checks 18 outgoing Java method
signatures during the existing NativeActivity JNI bootstrap. It puts the plain
integer table in a sealed memfd (the original format was 512 bytes). After exec the native process verifies
the seals, imports the record through a read-only mmap, and uses the table for
all outgoing methods and incoming callbacks. There is no VM after exec.

See [DEVICE_PROTOCOL.md](DEVICE_PROTOCOL.md) for the phone diagnosis, mapping
format, validation, and update commands. Both current variants capture the
device's IDs. The archived debug wrapper used a pinned AOSP profile. Other
private argument layouts outside the two adaptive payloads remain subject to
the scope limits documented below.

Download APKs and build evidence from the successful GitHub Actions run for the
exact source commit being tested. The `android17-arm64-v8a` and
`android17-x86_64` artifacts contain the APKs, build report, generated AIDL and
native-library archives. Generated AIDL sources and old build reports are not
checked into a `prebuilt/` directory: the configured Android SDK generates them
as declared Bazel action outputs from the versioned `.aidl` inputs.

Both APK variants use package `dev.execapp`, so installing one replaces the
other. Packaging verifies that the APKs have no DEX and that `hasCode=false` and
`extractNativeLibs=true` appear in the compiled manifest. Earlier x86_64 debug
and release builds passed the emulator scenario below; that historical result
does not establish device compatibility for a later source revision. ARM64
build/ELF checks likewise do not replace a run on an ARM64 device.

The tested image is AOSP API 37.0, x86_64, revision 6:

```text
Android/sdk_phone64_x86_64/emu64x:17/CE2A.260420.051.A3/16571990:userdebug/test-keys
```

The emulator used software TCG, SwiftShader, 4 GB RAM, and a 480 × 800 display.
SELinux stayed enforcing, and the app ran as an ordinary app UID. This is an
experiment for this framework generation and its enabled feature flags; it is
not a general Android framework implementation.

## What changed

### 1. Keep the service handles provided by `bindApplication`

The original executable ignored the binding request and tried to discover
`window` through the service manager. The emulator rejected that lookup under
its normal SELinux policy. Android already passes the authorized WindowManager
Binder handle in the request's service map.

The runtime now decodes the exact argument prefix through that map, retains
strong Binder references, and installs a native service cache before completing
attachment. It uses the supplied handle when opening its window session.
Malformed prefixes, unsupported providers/instrumentation, and missing window
capabilities fail explicitly. No service permission or policy was changed.

### 2. Create the client surface and use `relayout2`

This image enables `com.android.window.flags.use_client_surface`. The older
`relayout` path returned an empty surface. The runtime now creates the native
client surface, serializes it into `IWindowSession.relayout2`, and submits its
hardware buffers to that surface. The older server-surface path remains an
explicit build option for matching source layouts; it is not a fallback retry.

The additional private bridge is isolated in `graphics_bridge.cpp`. Actual
emulator exports, object lifetimes, and the nontrivial C++ return convention were
reviewed. ARM64 and x86_64 compiler probes and source/ELF evidence are included
under `evidence/private-abi-audit/`.

### 3. Recreate the release activity after replacing its application thread

The release route initially survived exec and rebound, but never received a
new native launch. Framework cleanup left the old activity record destroyed
with a stale resumed reference.

After binding, the native process allows a short opportunity for normal replay.
If no launch has arrived, it sends one explicit `startActivity` request for its
own component with `NEW_TASK | CLEAR_TASK`. This recreates its own task. The new
launch and all later lifecycle/input events are handled by the native endpoint.
The request is never repeated with guessed wire layouts. Both current variants
use this handoff route; the archived debug wrapper did not need this step.

### 4. Test the real native architecture and displayed pixels

The build supports `--abi x86_64` as well as the original ARM64 target, including
correct ELF machine checks and APK library directories. The test collector
requires a guest-kernel architecture match, so ARM native-bridge support in an
x86 emulator is not mistaken for an ARM `execve` test.

The collector also records the APK hash, isolates each run with a unique marker,
correlates milestones to one native PID, rejects crash/restart combinations,
collects screenshots and system diagnostics, and verifies teal → purple → teal
pixels independently from log messages. Input testing requires accepted Back
and a clean native exit.

## What “no Java” means here

| Variant | Earliest app-owned startup hook | Behavior |
| --- | --- | --- |
| Debug | Framework `android.app.NativeActivity` native callback | Captures framework state, discovers and compiles native readers, then execs in the same PID; `android:debuggable=true` |
| Release | Framework `android.app.NativeActivity` native callback | Performs the same discovery, validation, and same-PID exec; `android:debuggable=false` |

Neither APK contains application-authored Java/Kotlin or DEX. After exec the
runtime does not create a VM, call Java, or retain a companion framework host
process. A retained Binder driver FD is not a retained Java address space.
JNI and exact framework member access occur only during the pre-exec bootstrap.
The old `wrap.sh` remains available as a manual pinned-profile experiment, but
is not packaged into current APKs because it bypasses discovery. The optional
start-sequence reflection experiment remains disabled by default; it is
separate from public reflection used to resolve actual helper implementations.

The native runtime uses NDK Binder, hardware-buffer and surface APIs, plus a
small private C++ bridge. The build tools themselves use a host JDK for signing.
Java files under `src/platform/android17/protocol/` are reference snapshots for wire layouts and are
not compiled into the app.

## Build

The build uses SDK Platform 37.0, Build-Tools 37.0.0, and NDK
30.0.16248370. Python 3 and a full JDK 21 providing `java`, `javac`, and `keytool`
are required. Set `JAVA_HOME` to that JDK.
Use the Bazel version in `.bazelversion`. Bazel builds the selected AOSP DEX
sources in `third_party/aosp_dex/` with native C++ rules and resolves the pinned
`llvm-project` source through the Bazel Central Registry for Android. Host tests and Android TableGen
use matching installed LLVM 17 and LLD 17 development packages
(`llvm-17-dev llvm-17 liblld-17-dev zlib1g-dev libzstd-dev` on Ubuntu 24.04).
Set `EXECAPP_LLVM_CONFIG` to `llvm-config` when it is not available as
`llvm-config-17` on PATH. `EXECAPP_LLD_PREFIX` can identify a separate matching
LLD installation. Bazel declares the actual headers, libraries, tools, versions,
and hashes and verifies them with a linked host probe; it does not rebuild host
LLVM or LLD. Direct host probes use the resulting declared prefix and its
`llvm-system.json` provenance. Android LLVM/LLD use our vendored
`utils/bazel`-derived definitions in `third_party/llvm_bazel/`, with one selected
code-generation backend per ABI. Bazel caches each source compilation and
TableGen action; the APK does not build LLVM through CMake. Target static
libraries remain dependencies of the APK build. The Android configurator records the local SDK, NDK, and signing
tools. See [.github/CI.md](.github/CI.md) and
[third_party/README.md](third_party/README.md) for dependency pins and caching.

```sh
sdkmanager --channel=3 "platforms;android-37.0" "build-tools;37.0.0" "ndk;30.0.16248370"

python3 tools/configure.py \
  --sdk "$ANDROID_SDK_ROOT" \
  --ndk "$ANDROID_SDK_ROOT/ndk/30.0.16248370" \
  --abi x86_64

bazel build --config=android_x86_64 //:apks
```

For ARM64, configure with `--abi arm64-v8a` and build with
`--config=android_arm64`. ARM64 is the configurator's default ABI. The
configurator accepts both `android-37` and `android-37.0` platform directories
and extracted Build-Tools directories such as `android-37.0`. Use `--java-home`
or `--aidl-cpp-headers` for nonstandard installations.

The host tests build the selected AOSP DEX files and link system LLVM/LLD 17. They do not require
an Android SDK:

```sh
bazel test //:host_tests //third_party/aosp_dex:memory_loader_test //third_party/aosp_dex:source_integrity_test
```

The build uses the documented `rules_android_ndk` toolchain integration for
ordinary `cc_library` and `cc_binary` targets. `rules_android` resolves the SDK
tools. Each thin framework AIDL interface has a declared `aidl --lang=ndk` action;
its generated headers and C++ sources feed the native targets. Separate cached
SDK actions package, align, sign, and verify the APKs. The native payload has an executable interpreter
(`/system/bin/linker64`) despite its APK-friendly `libnative_app.so` filename.
Both payloads use 16 KiB ELF load-segment alignment.

The final native packaging adapter consumes the official `AndroidSdkInfo`
provider. Stock `android_binary` in pinned `rules_android` 0.8.1 includes a
Java/DEX pipeline, so it does not implement this project's strict no-app-DEX
container. The adapter keeps that container explicit and verifies its exact
contents. See [.github/CI.md](.github/CI.md) for the source references and graph.

The first Android LLVM build is substantial. CI restores Bazel's repository and
action caches. LLVM uses individual compilation actions, so completed objects
can be reused even if a later build step failed. Changing one build definition
preserves unaffected cached objects: reuse follows the
inputs and command line of each affected Bazel action.
Download installable APKs from the successful GitHub Actions run linked above.

### Diagnose a launch that has not reached exec

Capture both the bootstrap and replacement-process log tags:

```powershell
adb logcat -d -v threadtime -s ExecAppBootstrap:V ExecApp:V AndroidRuntime:E NativeActivity:V linker:E libc:E
```

`ExecAppBootstrap` covers discovery, compilation, and the handoff. `ExecApp`
starts in the replacement executable. A log ending at
`framework_transactions_captured` has completed transaction discovery but has
not yet confirmed framework layout compilation or `execve`. See
[DEVICE_LAYOUTS.md](DEVICE_LAYOUTS.md) for discovery diagnostics and evidence
limits. The automated device verifier already collects both tags.

For a native backtrace on an unrooted device, use a debuggable APK with Android
Studio's LLDB attachment where the device supports `run-as`. Direct shell access
to `debuggerd` can require root. Before `execve`, attach to `dev.execapp` with
the Native Only debugger, pause, and run `thread backtrace all`. See the
[Android Studio debugger documentation](https://developer.android.com/studio/debug).

### Signing during iterative work

By default, the Bazel build uses `rules_android`'s public development key for
both variants. The non-debuggable variant is still a development artifact.
The standalone Python build retains its temporary-key behavior. For a private
development certificate, configure a keystore using `--keystore` and `--key-alias`
and supply `ANDROID17_KEYSTORE_PASSWORD` (optionally `ANDROID17_KEY_PASSWORD`).
Alternatively, uninstall only the old `dev.execapp` test package before changing
certificates; uninstalling removes that installation's app data. The test runner
does not silently uninstall packages.

## Reproduce the emulator test

Install an API 37.0 **native x86_64** image and create a phone AVD using Android
Studio's Device Manager or the SDK command-line tools:

```sh
sdkmanager "emulator" "platform-tools" "system-images;android-37.0;default;x86_64"
```

For an AVD named `android17_poc`, the software-emulation command used the
following options (hardware acceleration can be used on a suitable host):

```sh
ANDROID_I_WANT_MY_TCG=yes emulator -avd android17_poc \
  -accel off -gpu swiftshader -memory 4096 -cores 4 \
  -no-window -no-audio -no-snapshot -no-boot-anim
```

Wait for `adb shell getprop sys.boot_completed` to return `1`. Software first
boot can take several minutes. The tested fresh image displayed system and
System UI ANR dialogs during initial boot; these were dismissed with their
normal **Wait** controls before the clean interaction runs. A dimmed app behind
such a dialog correctly fails the screenshot color test.

Install the screenshot-check dependency and run each variant:

```sh
python3 -m pip install -r requirements-test.txt

python3 tools/run_device.py build/ci-x86_64/android17-exec-debug.apk \
  --serial emulator-5554 --emulator-only --exercise-input --seconds 90 \
  --output evidence/retest-debug

python3 tools/run_device.py build/ci-x86_64/android17-exec-release.apk \
  --serial emulator-5554 --emulator-only --exercise-input --seconds 90 \
  --output evidence/retest-release
```

Use `--adb /path/to/adb` for a nonstandard SDK. `--exercise-input` sends two taps
and Back to the app; it requires Pillow. The collector writes `result.json`,
`logcat.txt`, `logcat-full.txt`, activity/process/package/window/input dumps, and
before/touch/restored/Back PNGs. The final reports shipped here are in
`evidence/debug-final/` and `evidence/release-final/`.

Expected milestones are native entry, attachment, bound service cache, native
binding, accepted window, relayout, submitted frame, native launch, native
resume, two touch toggles, accepted Back, and clean exit. Release also requires
matching bootstrap/native PID and start sequence. A frame-submission log by
itself is not evidence of visible pixels.

## Source-layout feature settings

All three settings below are `1` in the tested build. Use a different setting
only when it matches the target's actual framework layout.

| Direct build option | Bazel `--define` | Meaning |
| --- | --- | --- |
| `--toolkit-frame-rate-fields 0/1` | `toolkit_frame_rate_fields=0/1` | LayoutParams frame-rate fields |
| `--client-surfaces 0/1` | `client_surfaces=0/1` | Client-created surface + `relayout2`, versus the older server-surface path |
| `--intent-creator-token-field 0/1` | `intent_creator_token_field=0/1` | Final Intent creator-token presence marker in the native restart request |

`--reflection-start-seq` / Bazel `--define reflection_start_seq=true` enables the
existing optional pre-exec reflection experiment. It was not needed in the
successful release run. Build reports record the selected settings; observed
read-only platform flags are retained in `evidence/release-restart-flags.txt`.

## Implementation map

| Source | Responsibility |
| --- | --- |
| `src/platform/android17/bootstrap/bootstrap.cpp` | NativeActivity startup, discovery, start-sequence capture, Binder FD retention and exec |
| `src/platform/android17/bootstrap/framework_snapshot.*` | Pre-exec framework objects, exact member resolution and public ZIP/Parcel access |
| `src/platform/android17/bootstrap/dex_catalog.*`, `dex_instruction_decoder.*`, `parcel_compiler.*` | Verified AOSP DEX metadata, typed instruction decoding, and bounded reader extraction |
| `src/platform/android17/bootstrap/parcel_native_compiler.*` | Bootstrap-only LLVM code generation with direct public NDK scalar reads |
| `src/platform/android17/bootstrap/native_elf_linker.*` | Embedded LLD linking against the selected NDK stub and generated ELF validation |
| `src/platform/android17/bootstrap/framework_discovery.*` | Probe equivalence and native/reference writer-oracle validation |
| `src/platform/android17/common/bootstrap_state.*` | Sealed handoff, argument validation, PID pipe |
| `src/platform/android17/common/native_parcel.*` | Native artifact validation, sealed library ownership, FD loading and immutable installation |
| `src/platform/android17/common/native_parcel_reader.*`, `parcel_wire.*` | App-owned native Parcel helpers and generated-code entry ABI |
| `src/platform/android17/common/framework_protocol.*` | Validated immutable table of device transaction IDs |
| `src/platform/android17/runtime/framework_calls.*` | Native framework calls using the captured table |
| `src/integration/android17/main.cpp` | Native application-thread endpoint, main loop and application/backend composition |
| `src/platform/android17/runtime/client_transaction.*` | Bound service-map prefix and launch/lifecycle decoding |
| `src/platform/android17/runtime/activity_restart.*` | One native activity recreation after release handoff |
| `src/platform/android17/runtime/window_session.*` | Window creation, relayout, input channel, Back callback and drawing acknowledgment |
| `src/platform/android17/runtime/graphics_bridge.*` | Private SurfaceControl adapter and native buffer rendering |
| `src/platform/android17/runtime/input_channel.*` | InputTransport packets and FINISHED acknowledgments |
| `include/javaless/{app,content,graphics,os,view}/` | Portable C++23 frontend templates, lifecycle, contracts and domain values |
| `include/javaless/backend/`, `src/platform/ndk/`, `src/platform/jni/` | Backend contracts/compositions and version-independent NDK/JNI implementations |
| `src/integration/android17/` | Explicit application dispatch and frontend/backend domain conversion |
| `examples/demo/main.cpp` | Demo activity, drawing and touch policy |
| `tools/run_device.py` | Emulator/device evidence collection and interaction checks |

The supported app remains one fixed activity per native process, with no
providers, services, receivers, or Java application class. Arbitrary activity
recreation/configuration changes, richer Intent payloads, IME/accessibility,
and all other ActivityThread responsibilities are outside this demonstration.
Unknown unframed transaction layouts are rejected. The ARM64 artifacts and
other OEM/QPR builds need their own runtime validation.

## Provenance

The remaining reference protocol is pinned to AOSP `android-17.0.0_r1`. Reference source snapshots,
method IDs, and checksum locks are under `src/platform/android17/protocol/`; read `src/platform/android17/protocol/README.md`
for their roles. The original input's README, validation record, and build
report remain under `evidence/original/`. Baseline failures and the successful
runs are preserved separately so that a later build cannot be mistaken for the
original untested APKs.

`changes.patch` is a source-and-documentation diff against the supplied project.
The archive also includes the rebuilt artifacts and complete test evidence.

See `LICENSE` and `NOTICE` for project and bundled-source licensing.
