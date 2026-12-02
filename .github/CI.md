# Continuous integration

The [CI workflow](workflows/ci.yml) runs on every push, pull request, and manual
**Actions → CI → Run workflow** request.

## Checks and artifacts

| Job | What it does | Downloadable artifact |
| --- | --- | --- |
| Host tests | Runs all Python tests and compiles/runs the C++ host tests through `tests/run_host_tests.py`. This includes new tests added to that runner. | `host-tests` |
| Android APKs (arm64-v8a) | Builds and verifies both debug and release APKs for an ARM64 device. | `android17-arm64-v8a` |
| Android APKs (x86_64) | Builds and verifies both variants for a native x86_64 emulator. | `android17-x86_64` |

The Android jobs start after the host suite passes. Each successful Android
artifact contains:

- `android17-exec-debug.apk` and `android17-exec-release.apk`;
- `build-report.json`, including manifest, DEX absence, APK signature, alignment,
  native architecture, and executable-interpreter checks;
- `native-libraries.zip` with unstripped native libraries, and `generated-aidl.zip`;
- `toolchain.json` with the installed SDK/NDK package revisions;
- `SHA256SUMS` and build/configuration logs.

Logs are uploaded after failures when available. Artifacts are retained for 14
days. Download them from the completed workflow run's **Artifacts** section.

## Toolchain

CI uses Ubuntu 24.04, Python 3.12, and Temurin JDK 21. Android dependencies are
selected explicitly:

| Package | Version |
| --- | --- |
| Android command-line tools | 22.0 (build 15859902) |
| SDK platform | `platforms;android-37.0` |
| Build-Tools | `build-tools;37.0.0` |
| NDK | `ndk;30.0.16248370` |
| Native target API | 37 |

`sdkmanager --channel=3` makes the exact requested NDK package available even
while it is published in a preview channel. The configurator checks for API 37
native Binder libraries and required AIDL helper headers; an unavailable or
incomplete toolchain fails the job instead of silently selecting another API.
The wrapper explicitly selects the platform package's
`optional/libbinder_ndk_cpp` headers. AOSP's
[SDK packaging manifest](https://android.googlesource.com/platform/development/+/master/build/sdk.atree)
includes these C++ helpers alongside the platform; the job does not assume that
the NDK or the hosted runner already provides them.
Source-layout flags match the defaults documented in the project README.

Action revisions are pinned to full commit IDs. The pip download cache is keyed
by `requirements-test.txt`; the Android SDK cache is keyed by runner platform
and the selected package versions. Both ABI jobs use the same SDK cache because
the NDK contains both cross-compilers. APKs and signing material are outside
that cache.

## Signing and runtime validation

No repository secrets are required. The workflow token has `contents: read`,
and checkout credentials are not retained. Each Android job uses the build
driver's temporary development signing key. Its debug and release APKs share
that key, but a later run or the other ABI job can have a different certificate.
Do not expect these artifacts to update an installation signed by another run;
the existing README explains development keystores and reinstalling the test
package. APK output is consequently not promised to be byte-for-byte identical
between runs.

These jobs verify host behavior and produce installable APK containers. They
do not launch Android, exercise Binder against a physical phone, or prove a
particular OEM Parcel layout works. Use `tools/run_device.py` with an actual
API 37 device or native-architecture emulator for those checks.

## Local equivalent

Run the fast checks with:

```sh
python3 -m pip install -r requirements-test.txt
python3 tests/run_host_tests.py
```

The Android jobs call the existing `tools/configure.py` and
`tools/build_apk.py` through [build-android.sh](scripts/build-android.sh).
For ordinary local builds, follow the README's build commands; the CI wrapper
expects the SDK version variables, `ABI`, `JAVA_HOME`, and `RUNNER_TEMP` from
the workflow.
