# Validation — device-derived Binder IDs

Recorded 2026-12-02. **The current x86_64 release and debug APKs passed emulator
interaction tests.** The updated ARM64 APKs were rebuilt and verified as
artifacts; the ARM64 release remains a **candidate for the Nothing phone retest**.
Its successful launch and rendering on that phone have not been established.

The previous validation record is preserved at
[evidence/before-device-map/VALIDATION.md](evidence/before-device-map/VALIDATION.md).
Original input records remain under `evidence/original/`. Earlier successful
runs under `evidence/debug-final/` and `evidence/release-final/` describe the
preceding APKs. The new results below identify the current APK hashes.

## Current emulator results

| Check | Release | Debug |
| --- | --- | --- |
| Evidence | [device-map-release-final/result.json](evidence/device-map-release-final/result.json) | [device-map-debug-final/result.json](evidence/device-map-debug-final/result.json) |
| Result | Passed | Passed |
| Native PID / start sequence | 4158 / 83 | 4447 / 84 |
| Native entry count | 1 | 1 |
| Protocol table | Captured before exec; imported from sealed handoff | Bundled AOSP table |
| Same-PID / same-sequence exec | Verified | Not applicable to wrapper route |
| Native attachment, binding, window, launch and resume | All observed | All observed |
| Touch states | `1`, then `0` | `1`, then `0` |
| Back accepted / native exit | Yes / code 0 | Yes / code 0 |
| Collector errors / diagnostic errors | Empty / empty | Empty / empty |

The release log records:

```text
event=framework_transactions_captured count=28 remapped=0 outgoing_signatures=18
EXEC_BEGIN pid=4158 uid=10157 startSeq=83 ...
event=native_entry pid=4158 uid=10157 api=37 seq=83 mode=handoff ...
event=framework_protocol source=bootstrap count=28 ...
event=activity_restart_result result=0
event=native_exit code=0
```

Both runs independently verified these visible pixel counts in 480 × 800
screenshots, in addition to matching native input events:

| Screenshot in each run directory | Teal pixels | Purple pixels |
| --- | ---: | ---: |
| `before.png` | 73,868 | 0 |
| `after-touch.png` | 0 | 73,868 |
| `restored.png` | 73,868 | 0 |

Each directory contains `logcat.txt`, full system logcat, activity/process/
package/window/input dumps, and before/touch/restored/Back screenshots. The
collector isolates a run with a unique marker, requires one native process and
all milestones, and checks actual screenshot colors. Frame-submission logs
alone are insufficient. The debug report's false handoff-comparison field is
expected because that comparison applies to release.

## Environment and build

The emulator image was `system-images;android-37.0;default;x86_64`, revision 6:

```text
Android/sdk_phone64_x86_64/emu64x:17/CE2A.260420.051.A3/16571990:userdebug/test-keys
```

Android Emulator 37.3.10.0 (build 16970787), Platform Tools 37.0.3-16887417,
software TCG, SwiftShader, 4 cores, 4 GB RAM, and a 480 × 800 display were used.
The app ran under ordinary app UID 10157. The emulator environment is recorded
under [evidence/emulator/](evidence/emulator/); SELinux was enforcing and no
policy or platform feature flags were changed. The earlier read-only
`su 0 aflags list` diagnostic inspected flags only. App startup/runtime uses no
root helper, VM after exec, or Java companion process.

Both architectures were rebuilt with SDK Platform 37.0, Build-Tools 37.0.0,
NDK 30.0.16248370, and native API 37 through `tools/build_apk.py`. The build
reports verify:

- Correct native ELF architecture, bootstrap shared object, and native PIE with
  `/system/bin/linker64`; all load segments have 16 KiB alignment.
- Min/target SDK 37, `hasCode=false`, extracted native libraries, and no DEX.
- Debug includes `wrap.sh`; release is not debuggable and excludes it.
- All four APK signatures and ZIP alignments pass verification.
- Reflection start-sequence option is false. The three recorded wire-layout
  feature settings remain true.

Delivered reports are `prebuilt/x86_64/build-report.json` and
`prebuilt/arm64-v8a/build-report.json`. Their build-only runtime-validation field
is supplemented by the two emulator reports above. ARM64 compilation and
artifact checks do not establish device execution.

## Handoff and host checks

The final host suite passed **23 Python tests, 90 bootstrap checks, 67 mapping
checks, and 138 input checks**. The log is
[host-tests-device-map.log](host-tests-device-map.log). Bootstrap/mapping checks
cover same-process exec with captured non-pinned IDs, a 512-byte version 2
handoff, required seals, invalid/missing/duplicate codes, and once-only table
installation. Both-target strict C++ syntax checks passed, and all 18 outgoing
JNI signature literals independently matched the pinned AIDL declarations.

The release producer seals the memfd against writes, growth, shrinking, and
further seal changes. The native launch parser requires those seals with
`F_GET_SEALS` before its read-only `mmap`, copies and validates the record, then
unmaps it. Only scalar data survives; the map is installed before Binder worker
startup. The added seal requirement closes the unsealed-file truncation race
identified during review.

## Current APK SHA-256 hashes

```text
78942c84980b6d4989fb04ab73dacc7ee3c98f6577096280077c644c90827d9b  prebuilt/x86_64/android17-exec-debug.apk
718ba4082982a8ac4d61114c89114523d614b7de49a10dc60701a13f98879d07  prebuilt/x86_64/android17-exec-release.apk
a0137a5fb9f4e9beb733dc4c5301a3280c36542ae55177ffdae06ea60e1ff37f  prebuilt/arm64-v8a/android17-exec-debug.apk
88d20a03070cef6d62a7fcb4b1b1a808bb6079ab03c0836cc05b4117db234446  prebuilt/arm64-v8a/android17-exec-release.apk
```

The x86_64 hashes match their final run reports. Raw reports retain their build
machine paths under `build/device-map/`; delivered files are unchanged copies.

Principal evidence SHA-256:

```text
89202fe78646bd0fe5192010e80a4b6a8873c86118b95c4337aee5818919cccc  evidence/device-map-release-final/result.json
cf8e72485d0a2720e2ee0dede060057cdb54664c978ee7abe670e6fd1d4dd65e  evidence/device-map-debug-final/result.json
0365e48bad97e17ecce38550b56111a7fa336e35fcc419de96177c5b79a86964  host-tests-device-map.log
```

## Physical-phone evidence and limits

The user-provided log from the preceding ARM64 release on
`Nothing/Metroid/Metroid:17/CQ2A.260522.002-CP2A.260605.016/2609242115:user/release-keys`
showed successful exec followed by `attachApplication` dispatching to
`unbroadcastIntent` at the pinned code 29. That failure motivated this update;
it does not establish the corrected ARM64 candidate's success.

[DEVICE_PROTOCOL.md](DEVICE_PROTOCOL.md) explains the capture, native dispatch,
phone retest commands, and remaining limitations. The emulator's captured IDs
matched its AOSP pin (`remapped=0`). Thus these runs validate the new capture,
sealed handoff, and dispatch path, but not this phone's differing map. Number
and Java-signature checks do not validate Parcelable internals, oneway flags,
feature-dependent layouts, or private graphics ABIs. The debug wrapper still
uses pinned IDs. Other images, ARM64 runtime, configuration changes, and broader
ActivityThread behavior require separate testing.
