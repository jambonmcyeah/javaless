#!/usr/bin/env bash
# Exercise the ARM64 APK produced by this job on a fresh Android 17 ARM64 guest.
set -euo pipefail
: "${ANDROID_SDK_ROOT:?Android SDK root is required}"
: "${ANDROID_NDK:?The pinned NDK version is required for the ELF audit}"
: "${RUNNER_TEMP:?Temporary directory is required}"
apk=${1:?Usage: run-emulator-smoke.sh APK [OUTPUT_DIRECTORY]}
output=${2:-build/ci-arm64-v8a/emulator}
image_package='system-images;android-37.0;default;arm64-v8a'
image_directory="$ANDROID_SDK_ROOT/system-images/android-37.0/default/arm64-v8a"
emulator="$ANDROID_SDK_ROOT/emulator/emulator"
version_engine="$ANDROID_SDK_ROOT/emulator/qemu/linux-x86_64/qemu-system-x86_64"
engine="$ANDROID_SDK_ROOT/emulator/qemu/linux-x86_64/qemu-system-aarch64-headless"
readelf="$ANDROID_SDK_ROOT/ndk/$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf"
adb="$ANDROID_SDK_ROOT/platform-tools/adb"
avd_name=javaless_api37_arm64_smoke
serial=emulator-5554
emulator_pid=
boot_seconds=1800
mkdir -p "$output"

if [[ ! -f "$apk" ]]; then
    printf 'The APK from the current build is missing: %s\n' "$apk" >&2
    exit 2
fi
if [[ "$(uname -s)" != Linux || "$(uname -m)" != x86_64 ]]; then
    printf 'This job uses the official Linux x86_64 emulator package with an ARM64 TCG guest.\n' >&2
    exit 2
fi

cleanup() {
    result=$?
    trap - EXIT
    if [[ -n "$emulator_pid" ]]; then
        timeout 15 "$adb" -s "$serial" logcat -d -v threadtime > "$output/emulator-logcat.txt" 2>&1 || true
        timeout 15 "$adb" -s "$serial" shell getprop > "$output/guest-properties.txt" 2>&1 || true
        kill "$emulator_pid" 2>/dev/null || true
        wait "$emulator_pid" 2>/dev/null || true
    fi
    exit "$result"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

sdkmanager --sdk_root="$ANDROID_SDK_ROOT" --channel=0 --install \
    emulator platform-tools "$image_package" 2>&1 | tee "$output/sdk-install.log"
test -x "$engine"
test -x "$readelf"
cp "$ANDROID_SDK_ROOT/emulator/source.properties" "$output/emulator-package.properties"
cp "$image_directory/source.properties" "$output/system-image.properties"
# The version probe uses the SDK launcher's GUI engine; the actual guest uses
# its headless AArch64 engine. Give both the packaged libraries before either
# runs, without changing the loader environment of SDK tools or APK auditing.
emulator_environment=(
    "ANDROID_EMULATOR_LAUNCHER_DIR=$ANDROID_SDK_ROOT/emulator"
    "ANDROID_I_WANT_MY_TCG=yes"
    "LD_LIBRARY_PATH=$ANDROID_SDK_ROOT/emulator/lib64:$ANDROID_SDK_ROOT/emulator/lib64/qt/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
)
for binary in "$emulator" "$version_engine" "$engine"; do
    dependencies="$output/$(basename "$binary")-dependencies.txt"
    if ! timeout 15 env "${emulator_environment[@]}" ldd "$binary" > "$dependencies" 2>&1 ||
        grep -q 'not found' "$dependencies"; then
        printf 'Emulator host dependencies are unavailable: %s\n' "$binary" >&2
        cat "$dependencies" >&2
        exit 1
    fi
done
timeout 15 env "${emulator_environment[@]}" "$emulator" -version > "$output/emulator-version.txt" 2>&1
printf 'host=Linux/x86_64\nguest=Android/arm64-v8a\nacceleration=TCG\nmachine=virt\n' > "$output/acceleration.txt"
"$adb" version > "$output/adb-version.txt"
python3 - "$apk" "$output/source.json" "$readelf" <<'PY'
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile
sys.path.insert(0, str(Path('tools').resolve()))
from apk_common import verify_elf, verify_runtime_engine
apk = Path(sys.argv[1])
digest = hashlib.sha256()
with apk.open('rb') as stream:
    for block in iter(lambda: stream.read(1024 * 1024), b''):
        digest.update(block)
report = json.loads((apk.parent / 'build-report.json').read_text())
if report['abi'] != 'arm64-v8a' or report['platform_api'] != 37:
    raise ValueError('The current build report must describe the ARM64 API37 APK')
if not any(variant['sha256'] == digest.hexdigest() for variant in report['variants']):
    raise ValueError('APK bytes do not match the current build report')
# Inspect the executable actually packaged in this APK, including its full
# symbol table. A dynamically or statically absorbed libbinder is forbidden
# after exec; only our SDK implementation and platform/NDK calls belong there.
with tempfile.TemporaryDirectory(dir=os.environ['RUNNER_TEMP']) as temporary:
    with zipfile.ZipFile(apk) as archive:
        expected = {f'lib/arm64-v8a/{name}' for name in ('libbootstrap.so', 'libnative_app.so')}
        if {name for name in archive.namelist() if name.startswith('lib/')} != expected:
            raise ValueError('Expected exactly the two ARM64 native APK images')
        images = []
        for name, executable in [('libbootstrap.so', False), ('libnative_app.so', True)]:
            target = Path(temporary) / name
            with archive.open(f'lib/arm64-v8a/{name}') as source, target.open('wb') as destination:
                shutil.copyfileobj(source, destination)
            images.append(verify_elf(target, executable, 'arm64-v8a'))
        runtime = verify_runtime_engine(Path(temporary) / 'libnative_app.so',
                                        {'readelf': sys.argv[3]}, dict(os.environ))
source = {
    'checkout_commit': subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip(),
    'checkout_has_tracked_changes': subprocess.run(['git', 'diff', '--quiet', 'HEAD', '--']).returncode != 0,
    'apk': str(apk.resolve()),
    'apk_sha256': digest.hexdigest(),
    'host_architecture': 'x86_64',
    'expected_guest_architecture': 'aarch64',
    'expected_abi': 'arm64-v8a',
    'emulation': 'official Android emulator AArch64 engine, TCG, virt machine',
    'system_image_package': 'system-images;android-37.0;default;arm64-v8a',
    'packaged_elf_verification': images,
    'post_exec_runtime_audit': runtime,
    'scope': 'Android emulator runtime smoke; not physical-device or vendor compatibility evidence',
}
Path(sys.argv[2]).write_text(json.dumps(source, indent=2) + '\n')
PY

export ANDROID_USER_HOME="$RUNNER_TEMP/javaless-emulator/user"
export ANDROID_EMULATOR_HOME="$ANDROID_USER_HOME"
export ANDROID_AVD_HOME="$RUNNER_TEMP/javaless-emulator/avd"
mkdir -p "$ANDROID_USER_HOME" "$ANDROID_AVD_HOME"
printf 'no\n' | avdmanager create avd --force --name "$avd_name" \
    --package "$image_package" --path "$ANDROID_AVD_HOME/$avd_name.avd" \
    2>&1 | tee "$output/avd-create.log"
cat >> "$ANDROID_AVD_HOME/$avd_name.avd/config.ini" <<'EOF'
hw.lcd.width=480
hw.lcd.height=800
hw.lcd.density=160
hw.keyboard=yes
hw.audioInput=no
hw.camera.back=none
hw.camera.front=none
hw.sdCard=no
EOF

"$adb" start-server
if "$adb" devices | awk -v serial="$serial" '$1 == serial {found=1} END {exit !found}'; then
    printf 'Refusing to replace an existing emulator at %s\n' "$serial" >&2
    exit 2
fi
# Google's Linux package contains its AArch64 engine, but the launcher rejects
# cross-architecture guests. The engine's default x86-host ARM machine is the
# obsolete ranchu model; use the same virt model that its ARM-host path selects.
# These are the unmodified official emulator and system image, without NativeBridge.
env "${emulator_environment[@]}" "$engine" -avd "$avd_name" -port 5554 -no-window -no-audio \
    -no-snapshot -no-boot-anim -no-metrics -gpu swiftshader \
    -accel off -memory 4096 -cores 4 -show-kernel -qemu -machine virt \
    < /dev/null > "$output/emulator.log" 2>&1 &
emulator_pid=$!
deadline=$((SECONDS + boot_seconds))
booted=0
while (( SECONDS < deadline )); do
    if ! kill -0 "$emulator_pid" 2>/dev/null; then
        printf 'The emulator exited before Android completed boot.\n' >&2
        tail -100 "$output/emulator.log" >&2
        exit 1
    fi
    complete=$(timeout 15 "$adb" -s "$serial" shell getprop sys.boot_completed 2>/dev/null | tr -d '\r' || true)
    if [[ "$complete" == 1 ]]; then booted=1; break; fi
    sleep 5
done
if (( ! booted )); then
    printf 'The ARM64 guest did not complete boot within %s seconds.\n' "$boot_seconds" >&2
    exit 1
fi

guest_arch=$(timeout 60 "$adb" -s "$serial" shell uname -m | tr -d '\r')
guest_abi=$(timeout 60 "$adb" -s "$serial" shell getprop ro.product.cpu.abi | tr -d '\r')
native_bridge=$(timeout 60 "$adb" -s "$serial" shell getprop ro.dalvik.vm.native.bridge | tr -d '\r')
printf 'kernel=%s\nprimary_abi=%s\nnative_bridge=%s\n' \
    "$guest_arch" "$guest_abi" "$native_bridge" > "$output/guest-architecture.txt"
if [[ "$guest_arch" != aarch64 || "$guest_abi" != arm64-v8a || ( -n "$native_bridge" && "$native_bridge" != 0 ) ]]; then
    printf 'Expected a native ARM64 Android guest without NativeBridge; see guest-architecture.txt.\n' >&2
    exit 1
fi

python3 tools/run_device.py "$apk" --adb "$adb" --serial "$serial" \
    --emulator-only --seconds 1800 --input-timeout 120 --adb-timeout 180 \
    --exercise-input --output "$output/device" \
    2>&1 | tee "$output/device-run.log"
