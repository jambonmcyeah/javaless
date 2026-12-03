#!/usr/bin/env bash
# Configure Android tools, then build the complete APK dependency graph.
set -euo pipefail
: "${ANDROID_SDK_ROOT:?Android SDK root is required}"
: "${ANDROID_PLATFORM:?Android platform directory is required}"
: "${ANDROID_BUILD_TOOLS:?Build-Tools version is required}"
: "${ANDROID_NDK:?NDK version is required}"
: "${JAVA_HOME:?JDK root is required}"
: "${RUNNER_TEMP:?Temporary directory is required}"
: "${ABI:?Native ABI is required}"
case "$ABI" in
  arm64-v8a) native_config=android_arm64 ;;
  x86_64) native_config=android_x86_64 ;;
  *) printf 'Unsupported ABI: %s\n' "$ABI" >&2; exit 2 ;;
esac
output="build/ci-$ABI"
export ANDROID17_TOOLCHAIN_CONFIG="$RUNNER_TEMP/android-toolchain-$ABI.json"
mkdir -p "$output"
python3 tools/configure.py \
  --sdk "$ANDROID_SDK_ROOT" \
  --ndk "$ANDROID_SDK_ROOT/ndk/$ANDROID_NDK" \
  --platform-directory "$ANDROID_PLATFORM" \
  --build-tools "$ANDROID_BUILD_TOOLS" \
  --platform-api 37 \
  --native-api 37 \
  --abi "$ABI" \
  --java-home "$JAVA_HOME" \
  --aidl-cpp-headers "$ANDROID_SDK_ROOT/platforms/$ANDROID_PLATFORM/optional/libbinder_ndk_cpp" \
  --output "$ANDROID17_TOOLCHAIN_CONFIG" \
  2>&1 | tee "$output/configure.log"
python3 - "$ANDROID17_TOOLCHAIN_CONFIG" "$output/toolchain.json" <<'PY'
import json
from pathlib import Path
import sys
config = json.loads(Path(sys.argv[1]).read_text())
sdk = Path(config["sdk_root"])
packages = {
    "platform": sdk / "platforms" / config["platform_directory"],
    "build_tools": sdk / "build-tools" / config["build_tools"],
    "ndk": Path(config["ndk_root"]),
}
config["installed_package_properties"] = {
    name: (directory / "source.properties").read_text()
    for name, directory in packages.items()
}
Path(sys.argv[2]).write_text(json.dumps(config, indent=2) + "\n")
PY
# The APK owns its pre-exec DEX/Binder/LLVM dependencies. Also compile the
# standalone optional Android service facade, versioned Parcel codecs and the
# AAudio component against real NDK declarations/constants. Test fixtures are
# not packaged into the app.
bash .github/scripts/bazel-ci.sh build --config="$native_config" \
  //:apks //:android17_parcel_codecs //third_party/aosp_binder:binder_services //:aaudio_native_compile_test \
  --build_event_json_file="$PWD/$output/bazel-events.json" \
  2>&1 | tee "$output/build.log"
python3 - "$output" <<'PY'
import hashlib
from pathlib import Path
import shutil
import sys
output = Path(sys.argv[1])
artifacts = {
    "apks-debug.apk": "android17-exec-debug.apk",
    "apks-release.apk": "android17-exec-release.apk",
    "apks-build-report.json": "build-report.json",
    "apks-generated-aidl.zip": "generated-aidl.zip",
    "apks-native-libraries.zip": "native-libraries.zip",
}
checksums = []
for source, target in artifacts.items():
    destination = output / target
    shutil.copyfile(Path("bazel-bin") / source, destination)
    digest = hashlib.sha256()
    with destination.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    checksums.append(f"{digest.hexdigest()}  {target}")
(output / "SHA256SUMS").write_text("\n".join(checksums) + "\n")
PY
