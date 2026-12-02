# javaless — Android 17 exec / Binder experiment

A deliberately version-specific C++ Android app. It replaces its process image
with a native executable, implements its own application-thread Binder endpoint,
creates a WindowManager window, displays a hardware buffer, and handles touch
and Back without starting a Java VM after exec.

**The archived x86_64 APK variants passed a real Android 17 emulator run:** launch,
visible teal rectangle and white cross, touch to purple, second touch back to
teal, and Back followed by a clean native process exit. The release experiment
also preserved its PID and start sequence across exec and recreated its activity
through Binder in that same process. See [VALIDATION.md](VALIDATION.md) for the
exact build, hashes, screenshots, logs, and limits of the evidence. Those APKs
predate the adaptive reader work below; their results do not validate the new
LIEF/LLVM bootstrap on another device.

## Artifacts and scope

### Device-derived native Parcel readers

Both newly built variants now enter through the platform's NativeActivity.
Before `execve`, the C++ bootstrap uses LIEF to inspect the installed framework's
DEX reader methods, follows supported control flow and concrete helper calls,
and uses LLVM to compile the extracted Parcel operations into native code for
the APK's architecture. The initial adaptive payloads are `ApplicationInfo`
and `Configuration`, including their relevant superclass/nested readers.

The bootstrap compares actual, default, and copy objects' public Parcel writer
output against both its bounded reference reader and the generated native
function. Unknown reachable operations, unavailable framework bytecode, or
different per-instance schemas stop discovery before exec with a named error.
There are no manufacturer-name or build-fingerprint schema switches.

Handoff v4 carries native code and diagnostic metadata in a sealed memfd. The
replacement process maps sealed code read/execute and supplies fresh pointers
to its own C++ Parcel helpers. **LIEF, LLVM, JNI, and the reference interpreter
are bootstrap-only; there is no WASM or other added execution engine after
exec.** See [DEVICE_LAYOUTS.md](DEVICE_LAYOUTS.md) for the ABI, validation,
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

| Artifact directory | Architecture | Runtime validation |
| --- | --- | --- |
| `prebuilt/x86_64/` | Native x86_64 | Debug and release passed on the software-emulated Android 17 image below |
| `prebuilt/arm64-v8a/` | Native ARM64 | Rebuilt and APK/ELF-verified; not run on an ARM64 emulator or physical device |

Each directory contains `android17-exec-debug.apk`,
`android17-exec-release.apk`, a build report, generated AIDL, and unstripped
native libraries. Both variants use package `dev.execapp`, so installing one
replaces the other. The APKs have no DEX; `hasCode=false` and
`extractNativeLibs=true` are verified in the compiled manifest.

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
Java files under `protocol/` are reference snapshots for wire layouts and are
not compiled into the app.

## Build

The build uses SDK Platform 37.0, Build-Tools 37.0.0, and NDK
30.0.16248370. Python 3 and a JDK providing `java` and `keytool` are required.
Use the Bazel version in `.bazelversion`. Bazel builds LIEF through
`rules_foreign_cc`'s CMake rule and resolves the pinned `llvm-project` source
through the Bazel Central Registry for Android. Host tests and Android TableGen
use an installed LLVM 17 development package (`llvm-17-dev llvm-17` on Ubuntu
24.04). Set `EXECAPP_LLVM_CONFIG` to its `llvm-config` when it is not available
as `llvm-config-17` on PATH. Bazel declares its actual headers, shared libraries,
tools, version and hashes; it does not rebuild host LLVM. Target static libraries
remain dependencies of the APK build. The Android configurator records the local SDK, NDK, and signing
tools. See [.github/CI.md](.github/CI.md) and
[third_party/README.md](third_party/README.md) for dependency pins and caching.

```sh
sdkmanager "platforms;android-37.0" "build-tools;37.0.0" "ndk;30.0.16248370"

python3 tools/configure.py \
  --sdk "$ANDROID_SDK_ROOT" \
  --ndk "$ANDROID_SDK_ROOT/ndk/30.0.16248370" \
  --abi x86_64

bazel build //:apks
```

For ARM64, configure with `--abi arm64-v8a`. This is also the default. The
configurator accepts both `android-37` and `android-37.0` platform directories
and extracted Build-Tools directories such as `android-37.0`. Use `--java-home`
or `--aidl-cpp-headers` for nonstandard installations.

The host tests build pinned LIEF and link system LLVM 17. They do not require
an Android SDK:

```sh
bazel test //:host_tests
```

The APK action runs the SDK AIDL NDK generator, cross-compiles both ELF images,
links the manifest with `aapt2`, aligns the APK, signs it, and checks the compiled
manifest and signature. The native payload has an executable interpreter
(`/system/bin/linker64`) despite its APK-friendly `libnative_app.so` filename.
Both payloads use 16 KiB ELF load-segment alignment.

The first Android LLVM build is substantial. CI restores Bazel's repository and action
caches so completed dependency builds can be reused when their inputs match.
Download installable APKs from the successful GitHub Actions run linked above.

### Signing during iterative work

By default, a build creates a temporary development key for both variants. A
later build may therefore have a different certificate. For repeated update
installs, configure a development keystore using `--keystore` and `--key-alias`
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

python3 tools/run_device.py prebuilt/x86_64/android17-exec-debug.apk \
  --serial emulator-5554 --emulator-only --exercise-input --seconds 90 \
  --output evidence/retest-debug

python3 tools/run_device.py prebuilt/x86_64/android17-exec-release.apk \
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
| `src/bootstrap/bootstrap.cpp` | NativeActivity startup, discovery, start-sequence capture, Binder FD retention and exec |
| `src/bootstrap/framework_snapshot.*` | Pre-exec framework objects, exact member resolution and public ZIP/Parcel access |
| `src/bootstrap/lief_catalog.*`, `parcel_compiler.*` | LIEF-backed DEX metadata and bounded reader extraction |
| `src/bootstrap/parcel_native_compiler.*` | Bootstrap-only LLVM code generation and relocation-free text extraction |
| `src/bootstrap/framework_discovery.*` | Probe equivalence and native/reference writer-oracle validation |
| `src/common/bootstrap_state.*` | Sealed handoff, argument validation, PID pipe |
| `src/common/native_parcel.*` | Native artifact validation, sealed RX loading and immutable installation |
| `src/common/native_parcel_reader.*`, `parcel_wire.*` | App-owned native Parcel helpers and generated-code entry ABI |
| `src/common/framework_protocol.*` | Validated immutable table of device transaction IDs |
| `src/runtime/framework_calls.*` | Native framework calls using the captured table |
| `src/runtime/main.cpp` | Native application-thread endpoint, main loop and lifecycle acknowledgments |
| `src/runtime/client_transaction.*` | Bound service-map prefix and launch/lifecycle decoding |
| `src/runtime/activity_restart.*` | One native activity recreation after release handoff |
| `src/runtime/window_session.*` | Window creation, relayout, input channel, Back callback and drawing acknowledgment |
| `src/runtime/graphics_bridge.*` | Private SurfaceControl adapter and native buffer rendering |
| `src/runtime/input_channel.*` | InputTransport packets and FINISHED acknowledgments |
| `tools/run_device.py` | Emulator/device evidence collection and interaction checks |

The supported app remains one fixed activity per native process, with no
providers, services, receivers, or Java application class. Arbitrary activity
recreation/configuration changes, richer Intent payloads, IME/accessibility,
and all other ActivityThread responsibilities are outside this demonstration.
Unknown unframed transaction layouts are rejected. The ARM64 artifacts and
other OEM/QPR builds need their own runtime validation.

## Provenance

The remaining reference protocol is pinned to AOSP `android-17.0.0_r1`. Reference source snapshots,
method IDs, and checksum locks are under `protocol/`; read `protocol/README.md`
for their roles. The original input's README, validation record, and build
report remain under `evidence/original/`. Baseline failures and the successful
runs are preserved separately so that a later build cannot be mistaken for the
original untested APKs.

`changes.patch` is a source-and-documentation diff against the supplied project.
The archive also includes the rebuilt artifacts and complete test evidence.

See `LICENSE` and `NOTICE` for project and bundled-source licensing.
