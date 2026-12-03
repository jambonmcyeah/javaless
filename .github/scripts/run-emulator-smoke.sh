#!/usr/bin/env bash
# Exercise the APK produced by this job on a fresh, unmodified Android 17 guest.
set -euo pipefail
: "${ANDROID_SDK_ROOT:?Android SDK root is required}"
: "${RUNNER_TEMP:?Temporary directory is required}"
apk=${1:?Usage: run-emulator-smoke.sh APK [OUTPUT_DIRECTORY]}
output=${2:-build/ci-x86_64/emulator}
image_package='system-images;android-37.0;default;x86_64'
image_directory="$ANDROID_SDK_ROOT/system-images/android-37.0/default/x86_64"
emulator="$ANDROID_SDK_ROOT/emulator/emulator"
adb="$ANDROID_SDK_ROOT/platform-tools/adb"
avd_name=javaless_api37_smoke
serial=emulator-5554
emulator_pid=
mkdir -p "$output"

if [[ ! -f "$apk" ]]; then
    printf 'The APK from the current build is missing: %s\n' "$apk" >&2
    exit 2
fi
if [[ ! -r /dev/kvm || ! -w /dev/kvm ]]; then
    printf 'This runtime gate requires accessible /dev/kvm; software emulation is not used.\n' >&2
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

sdkmanager --sdk_root="$ANDROID_SDK_ROOT" --channel=3 --install \
    emulator platform-tools "$image_package" 2>&1 | tee "$output/sdk-install.log"
"$emulator" -version > "$output/emulator-version.txt" 2>&1
"$emulator" -accel-check > "$output/acceleration.txt" 2>&1
"$adb" version > "$output/adb-version.txt"
cp "$ANDROID_SDK_ROOT/emulator/source.properties" "$output/emulator-package.properties"
cp "$image_directory/source.properties" "$output/system-image.properties"
python3 - "$apk" "$output/source.json" <<'PY'
import hashlib
import json
from pathlib import Path
import subprocess
import sys
apk = Path(sys.argv[1])
digest = hashlib.sha256()
with apk.open('rb') as stream:
    for block in iter(lambda: stream.read(1024 * 1024), b''):
        digest.update(block)
source = {
    'checkout_commit': subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip(),
    'checkout_has_tracked_changes': subprocess.run(['git', 'diff', '--quiet', 'HEAD', '--']).returncode != 0,
    'apk': str(apk.resolve()),
    'apk_sha256': digest.hexdigest(),
    'expected_abi': 'x86_64',
    'system_image_package': 'system-images;android-37.0;default;x86_64',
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
"$emulator" -avd "$avd_name" -port 5554 -no-window -no-audio \
    -no-snapshot -no-boot-anim -no-metrics -gpu swiftshader \
    -accel on -memory 3072 -cores 2 < /dev/null > "$output/emulator.log" 2>&1 &
emulator_pid=$!
deadline=$((SECONDS + 600))
booted=0
while (( SECONDS < deadline )); do
    if ! kill -0 "$emulator_pid" 2>/dev/null; then
        printf 'The emulator exited before Android completed boot.\n' >&2
        tail -100 "$output/emulator.log" >&2
        exit 1
    fi
    complete=$(timeout 5 "$adb" -s "$serial" shell getprop sys.boot_completed 2>/dev/null | tr -d '\r' || true)
    if [[ "$complete" == 1 ]]; then booted=1; break; fi
    sleep 2
done
if (( ! booted )); then
    printf 'Android did not complete boot within ten minutes.\n' >&2
    exit 1
fi

python3 tools/run_device.py "$apk" --adb "$adb" --serial "$serial" \
    --emulator-only --seconds 120 --exercise-input --output "$output/device" \
    2>&1 | tee "$output/device-run.log"
