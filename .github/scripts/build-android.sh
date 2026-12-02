#!/usr/bin/env bash
# Called by CI after installing the exact SDK/NDK packages in ci.yml.
set -euo pipefail

: "${ANDROID_SDK_ROOT:?Android SDK root is required}"
: "${ANDROID_PLATFORM:?Android platform directory is required}"
: "${ANDROID_BUILD_TOOLS:?Build-Tools version is required}"
: "${ANDROID_NDK:?NDK version is required}"
: "${JAVA_HOME:?JDK root is required}"
: "${RUNNER_TEMP:?Temporary directory is required}"
: "${ABI:?Native ABI is required}"

case "$ABI" in
  arm64-v8a|x86_64) ;;
  *) printf 'Unsupported ABI: %s\n' "$ABI" >&2; exit 2 ;;
esac

output="build/ci-$ABI"
toolchain_config="$RUNNER_TEMP/android-toolchain-$ABI.json"
mkdir -p "$output"

python tools/configure.py \
  --sdk "$ANDROID_SDK_ROOT" \
  --ndk "$ANDROID_SDK_ROOT/ndk/$ANDROID_NDK" \
  --platform-directory "$ANDROID_PLATFORM" \
  --build-tools "$ANDROID_BUILD_TOOLS" \
  --platform-api 37 \
  --native-api 37 \
  --abi "$ABI" \
  --java-home "$JAVA_HOME" \
  --aidl-cpp-headers "$ANDROID_SDK_ROOT/platforms/$ANDROID_PLATFORM/optional/libbinder_ndk_cpp" \
  --output "$toolchain_config" \
  2>&1 | tee "$output/configure.log"

# Reports retain exact installed package revisions and toolchain paths.
python - "$toolchain_config" "$output/toolchain.json" <<'PY'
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

# The build driver creates a temporary development key and deletes it at exit.
python tools/build_apk.py \
  --toolchain-config "$toolchain_config" \
  --debug-apk "$output/android17-exec-debug.apk" \
  --release-apk "$output/android17-exec-release.apk" \
  --build-report "$output/build-report.json" \
  --generated-aidl "$output/generated-aidl.zip" \
  --native-libraries "$output/native-libraries.zip" \
  --toolkit-frame-rate-fields 1 \
  --client-surfaces 1 \
  --intent-creator-token-field 1 \
  2>&1 | tee "$output/build.log"

(
  cd "$output"
  sha256sum android17-exec-debug.apk android17-exec-release.apk \
    build-report.json generated-aidl.zip native-libraries.zip > SHA256SUMS
)
