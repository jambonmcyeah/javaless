# Continuous integration

The [CI workflow](workflows/ci.yml) runs on every push, pull request, and manual
**Actions → CI → Run workflow** request. Build the same graph locally with
`bazel test //:host_tests` and, after selecting Android tools,
`bazel build --config=android_arm64 //:apks` (or `android_x86_64`).

Pushes, pull requests, and default manual runs build **ARM64 APKs only**.
To also build x86_64 APKs, enable **Also build x86_64 APKs** when starting a
manual run (`build_x86_64: true`). Keeping x86_64 opt-in reduces competition
between the two LLVM compilation caches for the repository's cache capacity.

## Checks and artifacts

| Job | What it does | Downloadable artifact |
| --- | --- | --- |
| Host tests | Compiles with Clang 21, builds selected AOSP AIDL/DEX/Binder/libutils and shared libbase, links system LLVM/LLD 17, runs Python/native/SDK/compiler tests, the controlled AAudio wrapper fixture, and the Nothing/Pixel framework corpus, tests optional RPC/TLS explicitly, then checks JNI snapshots against JDK 21. | `host-tests` |
| Android APKs (arm64-v8a) | Builds target bootstrap dependencies, the standalone service facade, the real-NDK AAudio compile fixture, and both APK variants for ARM64. | `android17-arm64-v8a` |
| Android APKs (x86_64), manual opt-in | Builds target bootstrap dependencies, the standalone service facade, the real-NDK AAudio compile fixture, and both variants for native x86_64. | `android17-x86_64` |

Host tests and the enabled Android ABI builds start independently in parallel.
Each successful Android artifact contains:

- `android17-exec-debug.apk` and `android17-exec-release.apk`;
- `build-report.json`, including manifest, DEX absence, APK signature,
  alignment, native architecture, and executable-interpreter checks;
- AOSP DEX/Binder/libutils/libbase and LLVM/LLD build provenance in that report, with source, build-definition,
  and compiled-library hashes;
- `native-libraries.zip` with unstripped native libraries, and `generated-aidl.zip`;
- `toolchain.json` with the installed SDK/NDK package revisions;
- `SHA256SUMS`, configuration/build logs, and Bazel build events.

Logs are uploaded after failures when available. Artifacts are retained for 14
days. Download APKs from a successful run's **Artifacts** section at the
[GitHub workflow page](https://github.com/jambonmcyeah/javaless/actions/workflows/ci.yml).
An artifact containing only logs is not a completed APK build.

The public layout uses `core/`, `backend/contracts/`, `backend/<name>/`, and
`sdk/` include paths. `//:backend_composition_test` checks the actual NDK and
Android 17 provider declarations and selected frontend types with explicit host
native-header fixtures. `//:backend_composition_native_compile_test` compiles the
same assertions with genuine NDK headers for each enabled Android ABI. The checks cover
component availability and the read-only Bundle codec without invoking a native
operation. Native target source lists preserve the bootstrap/runtime split even
when files share an Android subsystem directory; `-fno-rtti` remains confined to
`libbootstrap.so` to match its pinned LLVM dependency.

The AAudio component is optional: `//:ndk_audio` links only the platform audio
library, while `//:aaudio_test` uses an explicit Linux host C ABI fixture.
Each enabled Android job also builds `//:aaudio_native_compile_test` against genuine NDK
headers. These tests establish wrapper and build compatibility, not device audio
quality or latency; the fixtures are not APK payloads. For a dependency-light
local run, use `CXX=clang++-21 python3 tests/run_host_tests.py --audio-only`.

## One Bazel dependency graph

`rules_android_ndk` 0.1.3 resolves the NDK C++ toolchain for the explicit
`android_arm64` and `android_x86_64` platforms. Native SDK libraries, the bootstrap
DSO, and the replacement PIE are ordinary `cc_library`/`cc_binary` targets. A
small pinned patch loads C++ rules/providers explicitly for Bazel 9; it preserves
the upstream NDK toolchain configuration. NDK registration is limited to Android
configurations, so host tests remain independent of Android installations.

`rules_android` 0.8.1 resolves the installed SDK and supplies `AndroidSdkInfo`.
Each framework AIDL input has its own `--lang=ndk` generation action, with
declared C++ sources and I/Bn/Bp headers. Native compilation consumes these
outputs and the SDK's Binder C++ helper headers. Resource compilation, native
ELF auditing, assembly, alignment, signing, and final APK verification are
separate actions using SDK-provided tools.

The final packaging rule is a small native adapter. The pinned upstream
[`android_binary` implementation](https://github.com/bazelbuild/rules_android/blob/v0.8.1/rules/android_binary/impl.bzl)
generates Java inputs and enters a DEX/R8 pipeline; it has no `has_code`/no-DEX
switch. This project instead consumes the official
[`AndroidSdkInfo` tools](https://github.com/bazelbuild/rules_android/blob/v0.8.1/rules/android_sdk.bzl)
and verifies `hasCode=false`, no app DEX, and exactly the two required ELF images.
It does not run a Java packaging pipeline and strip its DEX afterward.

The selected Android 17 AOSP `libdexfile`, instruction-decoder, and support
sources are checked in under `third_party/aosp_dex/`. They compile with native
Bazel C++ actions for both host and Android. The upstream enum generator is a
separate declared action. `UPSTREAM.json` records the original revisions and
file hashes, and the source-integrity test checks the documented adaptations.
The `AospNativeProvenance` action hashes source files and actual static archives;
it neither compiles nor downloads dependencies. There is no LIEF dependency.

The selected Binder/libutils port and shared libbase also use native Bazel C++
actions. Default builds exclude RPC/TLS; its explicitly enabled host test links
BoringSSL and exercises real raw and mutually pinned TLS Binder transactions.
The optional Android service facade generates its seven structured C++ AIDL
bindings with SDK `--lang=cpp` actions. These inputs live under the Android 17
backend; generated bindings are build outputs and are not stored in `prebuilt/`.

Android LLVM's source comes from the actual BCR `llvm-project` repository.
Our maintained snapshot of the upstream `utils/bazel` build definitions is in
`third_party/llvm_bazel/`. Its provenance identifies the exact BCR redistribution
used for the import and records baseline file hashes. We apply the checked-in
definitions to separate AArch64 and X86 source facades, enabling exactly one
backend in each. The facades never modify the BCR source cache.

TableGen, C++/assembly compilation, and static archiving are ordinary Bazel
actions using the official NDK toolchain. LLD's ELF/Common targets carry their
transitive LLVM dependencies through native `CcInfo`. The APK graph has no
CMake LLVM build/install action and no intermediate LLVM installation tree.
The `LlvmNativeProvenance` action only hashes the already built archives and
records source, local overlay, NDK, and host-tool identity.
Host tests link the installed LLVM 17 shared library and matching LLD 17 ELF/Common
archives; Android generation uses host `llvm-tblgen`. CI installs Ubuntu 24.04's
`llvm-17-dev`, `llvm-17`, `liblld-17-dev`, `zlib1g-dev`, and `libzstd-dev` packages
from the signed Ubuntu archive. No host LLVM or LLD source build runs.

`@execapp_system_llvm` exposes only public headers, selected LLVM shared and LLD static libraries,
`llvm-config`, and TableGen as Bazel inputs. It records their actual version and
SHA-256 hashes in `llvm-system.json`; changing them invalidates dependent actions.
Both LLVM tools and a linked LLD version probe must report matching versions.
The system patch release may
differ from Android's pinned 17.0.4; Android provenance records this distinction
and the host manifest hash. A relocatable query adapter keeps host test include
and library paths inside their declared runfiles. TableGen generation uses the
declared installed host executable and shared-library files; it does not build
`llvm-tblgen` from source. The tool's other distro runtime libraries remain
dependencies of the host execution platform; the cache namespace also records
the runner image and host-toolchain fingerprint. AOSP DEX and LLVM supply
`CcInfo` directly. The packaging action receives compiled ELF files and does
not compile C++ itself.

An APK bootstrap-only action embeds the selected ABI/API NDK Binder link stub.
The generated readers import the public platform Binder library; the stub is
not a substitute runtime library and does not enter the replacement executable.

Only `libbootstrap.so` links AOSP DEX, vendored Binder/support, LLVM, and LLD. The packaging driver checks the
replacement executable's actual dynamic dependencies and symbol table for
compiler, VM, reader-interpreter, or vendored Binder/support leakage. Existing
private graphics calls use libraries supplied by the phone; this audit does not
claim that every version-specific runtime call is a public NDK API. Both APK variants discover and
compile framework readers before `execve`; debug does not package the old
`wrap.sh` shortcut.

## Toolchain

CI uses Ubuntu 24.04, Python 3.12, and Temurin JDK 21. Host C++ compilation uses
Clang 21 with the installed GCC 14 standard library. The setup script compiles
and executes a probe in C++26 mode for `std::expected` and Clang attributes before enabling
the cache. This compiler is separate from the installed LLVM/LLD 17 libraries
used by the host native reader compiler and Android TableGen actions.

Android configurations select the installed JDK's runtime and compilation
toolchains explicitly, including `@local_jdk//:all`; setting only a Java runtime
version would still let the upstream default compilation toolchain fetch a
second JDK. A full JDK with `javac` is required for SDK helper actions.
Upstream SDK Python helpers retain their declared managed Python runtime;
project host tests use the Python 3.12 installed by the workflow.

| Package | Version |
| --- | --- |
| Bazel | 9.3.3, matching `.bazelversion` |
| rules_android / rules_android_ndk | 0.8.1 / 0.1.3 with the Bazel 9 explicit-load patch |
| rules_cc | 0.2.19 |
| Optional Binder RPC/TLS | `boringssl@0.20261105.0`; disabled in default app builds |
| AOSP DEX | Selected Android 17 r1 sources; exact component commits in `third_party/aosp_dex/UPSTREAM.json` |
| Host C/C++ compiler | Clang 21 with the installed GCC 14 standard library |
| Android LLVM BCR module | `llvm-project@17.0.4.bcr.1`, upstream LLVM 17.0.4 |
| Host LLVM/LLD | Matching system LLVM/LLD 17; actual files and versions recorded |
| Android command-line tools | 22.0, build 15859902 |
| SDK platform | `platforms;android-37.0` |
| Build-Tools | `build-tools;37.0.0` |
| NDK | `ndk;30.0.16248370` |
| Native target API | 37 |

[`bazel-contrib/setup-bazel`](https://github.com/bazel-contrib/setup-bazel)
0.19.2 uses the runner's Bazelisk and the version in `.bazelversion`. It also
restores and saves Bazel's build-output cache. GitHub Actions dependencies are pinned to
full commit IDs. The AOSP provenance and LLVM lock record their source and build selections.

[`android-actions/setup-android`](https://github.com/android-actions/setup-android)
v4 downloads the pinned command-line tools and sets up `sdkmanager`. Its
`packages` input is empty because the following step installs the exact SDK,
Build-Tools, and NDK packages listed above. `sdkmanager --channel=3` makes the
requested NDK available while it is published in a preview channel. The
configurator checks the API 37 native Binder
libraries and selected AIDL helper headers. CI explicitly uses the platform
package's `optional/libbinder_ndk_cpp` tree, following the
[AOSP SDK packaging manifest](https://android.googlesource.com/platform/development/+/master/build/sdk.atree).
Missing prerequisites fail the build rather than select another API.

Cold Android LLVM builds are substantial. The workflow permits 180 minutes for host
tests and 240 minutes for each Android job, with two Bazel actions requested.
These are limits, not expected durations. Successful individual native actions can be reused from
the disk cache even when a later compile or final APK step fails.

## Cache build outputs only

GitHub cache storage is reserved for Bazel action outputs: compiled objects,
libraries, generated TableGen files, and other completed build actions.
`setup-bazel` owns their configuration, restoration, and saving through its
`disk-cache` input. Host and Android ABI cache namespaces remain separate.

The repository currently has a 10 GB GitHub Actions cache budget, shared by all
jobs, branches, and saved cache snapshots. Bazel 9.3.3 has no disk-cache size or
age pruning enabled by default, and neither this workflow nor `setup-bazel`
adds a smaller limit. Removing download caches therefore makes the freed
storage available to build-output snapshots automatically; there is no separate
Bazel allocation to increase. Keep size and age pruning unset so an arbitrary
per-job cap does not discard reusable compiler outputs. GitHub's quota and
retention policy still apply to the saved snapshots.

Downloaded dependencies and tools are not persisted in GitHub caches:

- `bazelisk-cache`, `repository-cache`, and `external-cache` are disabled.
- Python packages are installed without `setup-python` dependency caching.
- Android command-line tools, SDK, Build-Tools, and NDK are downloaded without
  an `actions/cache` step.

Tool and dependency downloads may still use temporary local caches within a
job; those directories are not uploaded and consume no GitHub cache quota.

There are no separate Bazel `actions/cache` steps. The action saves completed
outputs in its post step after an ordinary build failure, but skips that step
when the workflow is canceled. Completed AOSP DEX and LLVM compilation actions
are independently reusable; neither library is hidden inside one CMake build action.

The action hashes the declared build and dependency inputs. Disk-cache names
also include a host-toolchain fingerprint; Android names distinguish ABI and NDK
revision. Restore prefixes allow older entries to seed a new build, and Bazel's
action hashes determine which outputs match. A small ignored run/job marker is
included in the input hash so a source-only change or a rerun can save newly
completed actions even when BUILD files are unchanged. Each job gets a new save
key because GitHub cache entries cannot be updated in place. System LLVM files
are installed by apt and declared directly; they are not compiled or stored as
a Bazel action output.

The host fingerprint includes the runner image and compiler, Python, JDK, and
system LLVM/LLD versions and inputs. [identify-host-tools.sh](scripts/identify-host-tools.sh)
computes it before `setup-bazel` runs. [bazel-ci.sh](scripts/bazel-ci.sh) passes it
into the action environment and supplies a stable action PATH. It does not
override the cache paths or the output base configured by `setup-bazel`.

The Bazel output base is `$RUNNER_TEMP/javaless-bazel-output`; it is not uploaded.
Signing keys and credentials are outside all cache paths. GitHub can evict old entries when its
cache quota is reached; the workflow remains correct with an empty cache.

Native dependency actions receive a separate NDK-only toolchain description.
SDK packaging tools, Java files, and signing configuration are outside those
inputs, so changing those settings alone does not rebuild target LLVM or AOSP DEX.

References:
[setup-bazel inputs and caching](https://github.com/bazel-contrib/setup-bazel/tree/f34d6a05eae3c24acab7fa54587492daeaeffdab),
[setup-android inputs](https://github.com/android-actions/setup-android/tree/be39fa834029ff78f1a44aa3bb0819b8fc2bd8fd),
[Bazel caching](https://bazel.build/remote/caching),
[GitHub dependency caching](https://docs.github.com/en/actions/reference/workflows-and-actions/dependency-caching).

## Signing and runtime validation

No repository secrets are required. The workflow token has `contents: read`,
and checkout credentials are not retained. Without a configured keystore, the
Bazel packaging rule uses `rules_android`'s public development key for both
variants and records `bazel-development-key` in the report. The non-debuggable
APK is still a development artifact. An explicit private keystore and password
environment variables remain supported. Installing over an APK with a different
certificate requires a deliberate uninstall first. APK bytes are not promised
to be identical between runs.

Both APKs include project and dependency notices under `assets/licenses/`.
The workflow checks host behavior and APK contents; it does not install or run
an emulator. Launch, drawing, touch, and Back are checked separately with
`tools/run_device.py` on an actual API 37 device or native-architecture emulator.

The authorized Nothing and Pixel framework JARs are committed under
[`tests/frameworks`](../tests/frameworks/README.md). The host test target verifies
their manifest hashes and compiles `ApplicationInfo` and `Configuration` readers
using the selected AOSP DEX sources and system LLVM/LLD. It loads the emitted host ELF libraries, but
does not execute it against real Parcel writers. The JSON corpus report is
included in `host-tests` inside Bazel's `test.outputs/outputs.zip`. These tests
are part of CI; obtaining additional ROMs does not gate APK production.

## Local commands

After installing the prerequisites in the project README:

```sh
python3 -m pip install -r requirements-test.txt
# Install Clang 21 and a standard library with std::expected first; CI uses
# .github/scripts/setup-system-llvm.sh for the pinned Ubuntu setup.
sudo apt-get install llvm-17-dev llvm-17 liblld-17-dev zlib1g-dev libzstd-dev  # Ubuntu 24.04
export CC=clang-21 CXX=clang++-21
export EXECAPP_LLVM_CONFIG=/usr/bin/llvm-config-17
bazel test //:host_tests //third_party/aosp_dex:memory_loader_test //third_party/aosp_dex:source_integrity_test
python3 tests/run_snapshot_jvm_test.py --require-jdk

python3 tools/configure.py \
  --sdk "$ANDROID_SDK_ROOT" \
  --ndk "$ANDROID_SDK_ROOT/ndk/30.0.16248370" \
  --abi arm64-v8a
bazel build --config=android_arm64 //:apks
```

`python3 tests/run_host_tests.py` remains a local entry point after
`bazel build //:dex_host`. It reads the verified AOSP archive manifest from
`bazel-bin/dex_host-build.json`, or the path in `EXECAPP_DEX_MANIFEST`.
Its native LLVM/LLD and framework corpus checks require `LLVM_CONFIG` and
`EXECAPP_SYSTEM_LLVM_PREFIX` from a verified `tools/system_llvm.py configure`
installation. The Bazel host-test target supplies all these inputs and always
runs that coverage.
Set `EXECAPP_LLVM_CONFIG` for a nonstandard LLVM 17 installation. Without it,
the repository searches for `llvm-config-17` on PATH. Local builds can retain
completed Android LLVM/AOSP DEX outputs between invocations with
`--disk_cache=/absolute/path/to/bazel-actions` and verified downloads with
`--repository_cache=/absolute/path/to/bazel-repository`.

[build-android.sh](scripts/build-android.sh) is the CI equivalent of configuring
the SDK/NDK and building `//:apks`. It copies the five Bazel outputs to the
artifact directory and records their hashes.
