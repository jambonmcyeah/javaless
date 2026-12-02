# Validation record — repaired Android 17 exec POC

Recorded 2026-12-02. **The rebuilt x86_64 debug and release APKs both passed an
Android 17 emulator interaction test.** Each launched a visible native window,
changed teal → purple → teal in response to two touches, accepted Back, and
exited cleanly. The release run also preserved its PID and start sequence across
exec. The ARM64 APKs were rebuilt and checked as artifacts; **ARM64 execution was
not tested**.

The machine-readable summary is [TEST_RESULTS.json](TEST_RESULTS.json). This
record supersedes the original build-only validation for the repaired artifacts.
The original documents and report remain under [evidence/original/](evidence/original/).

## Tested environment

| Item | Observed value |
| --- | --- |
| Android system image | `system-images;android-37.0;default;x86_64`, revision 6 |
| Android release / API | Android 17 / API 37, full SDK version 37.0 |
| Image build | `CE2A.260420.051.A3`, incremental `16571990`, `userdebug/test-keys` |
| Native guest architecture | x86_64 CPU ABI and x86_64 kernel; no ARM translation used for these exec tests |
| Android Emulator | 37.3.10.0, build ID 16970787 |
| Platform Tools | 37.0.3-16887417 |
| Emulator execution | Software TCG (`-accel off`), SwiftShader, 4 cores, 4,096 MB RAM |
| Display | 480 × 800 pixels; app window 480 × 728 pixels |
| Device serial | `emulator-5554` |
| App identity | Package `dev.execapp`, ordinary untrusted app UID 10157 in both final runs |
| SELinux | Enforcing, including the check after both final tests |
| Build SDK | SDK Platform 37.0, Build-Tools 37.0.0 |
| Build NDK | 30.0.16248370 (r30), C++17, native API 37 |
| Protocol source baseline | AOSP `android-17.0.0_r1`, with checked source locks in `protocol/` |

Full device fingerprint:

```text
Android/sdk_phone64_x86_64/emu64x:17/CE2A.260420.051.A3/16571990:userdebug/test-keys
```

Environment evidence: [emulator-environment.json](evidence/emulator/emulator-environment.json),
[controller-launch.json](evidence/emulator/controller-launch.json),
[device-properties.txt](evidence/emulator/device-properties.txt), and
[selinux-after-tests.txt](evidence/emulator/selinux-after-tests.txt).
The environment preparation record's `app_test_performed_by_this_agent: false`
describes the preparation step; the subsequent app results are the two final
run reports below. Collector timestamps use UTC; the guest's logcat clock uses
its configured Asia/Tokyo time zone.

The app did not require a root runtime, privileged helper, Java keeper process,
SELinux change, hidden-API exemption, or platform feature-flag change. During
diagnosis, a **read-only** `su 0 aflags list` command inspected the image's
existing flag values; this was not part of app startup and did not modify them.
The recorded output is [release-restart-flags.txt](evidence/release-restart-flags.txt).
ADB was used externally to install, launch, inject test input, and collect evidence.

## Final emulator results

| Observation | Debug wrapper | Release NativeActivity handoff |
| --- | --- | --- |
| Result | Passed | Passed |
| Native PID | 4459 | 4583 |
| Native entry count in isolated run | 1 | 1 |
| Runtime mode | `wrapped` | `handoff` |
| Start sequence | 95 | 96 |
| Bind service map | 20 services, including `window` | 20 services, including `window` |
| Attachment and binding | Passed | Passed |
| Native window / client surface | Added, relaid out, frame submitted | Added, relaid out, frame submitted |
| Launch and resume | Observed | Observed |
| Native activity recreation | Not needed | One Binder restart request, result 0 |
| Touch states | `1`, then `0` | `1`, then `0` |
| Back | `accepted=1` | `accepted=1` |
| Final native exit | `code=0` | `code=0` |
| Collector errors / diagnostic errors | Empty / empty | Empty / empty |

The debug report is [evidence/debug-final/result.json](evidence/debug-final/result.json)
and its app log is [logcat.txt](evidence/debug-final/logcat.txt). The release
report is [evidence/release-final/result.json](evidence/release-final/result.json)
and its app log is [logcat.txt](evidence/release-final/logcat.txt). Each directory
also contains full system logcat, launch output, activity/package/window/input
and process dumps, and screenshots.

The collector isolates each run with a unique marker, selects one native PID,
requires all startup and interaction milestones for that process, and rejects
crashes or additional native starts that could hide a failed launch. The final
reports contain one native entry each. In the debug report,
`same_pid_and_start_seq_handoff: false` is expected: that criterion applies to
the release bootstrap, not the wrapper route.

### Release exec evidence

The release app log records the following sequence in PID 4583:

```text
Captured startSeq through direct JNI
EXEC_BEGIN pid=4583 uid=10157 startSeq=96 ... keepaliveCount=1
 event=native_entry pid=4583 uid=10157 api=37 seq=96 mode=handoff ...
 event=bound_services count=20 window=1
 event=activity_restart_requested pid=4583 mode=handoff
 event=activity_restart_result result=0
 event=native_launched ...
 event=native_resumed pid=4583
 event=native_exit code=0
```

The matching PID and start sequence demonstrate the intended same-process exec
handoff on this image. Direct JNI field access succeeded; the optional
`reflection_start_seq` experiment was **false** in the tested build. This
observation does not establish that the field is accessible under every other
Android image's hidden-API settings.

The APK contains no application DEX. The release path briefly uses the existing
platform NativeActivity framework before the native callback executes the new
process image. After exec, the implementation does not start a VM, call Java,
or retain a Java companion process. This claim concerns the app's replacement
process; Android's surrounding system services still use their normal framework.

### Visible-pixel and input evidence

Frame-submission and resume log messages were not accepted as visual proof.
The collector captured actual 480 × 800 screenshots and counted the app's
expected colored patch:

| Screenshot, in each final run directory | Teal pixels | Purple pixels |
| --- | ---: | ---: |
| `before.png` | 73,868 | 0 |
| `after-touch.png` | 0 | 73,868 |
| `restored.png` | 73,868 | 0 |

Both debug and release independently produced those exact counts. Touch events
also produced matching native `touch_toggle` values `1`, then `0`. Back was
accepted and followed by clean native exit; `after-back.png` is preserved for
each run. The color checks validate the displayed patch and its round trip,
not a general pixel-perfect UI or every possible lifecycle transition.

An earlier run in [evidence/debug-client-surface/](evidence/debug-client-surface/)
correctly **failed** the pixel gate: `before.png` contained zero qualifying teal
pixels while a system ANR dialog dimmed the display. Initial software-emulated
boot had produced system / System UI ANR dialogs. They were dismissed with the
normal **Wait** controls, with intermediate screenshots preserved in that
directory, before the clean final runs. The failed report remains a failure;
it was not converted into a pass on the strength of rendering logs.

## Observed failures and corrections

1. **Window service lookup was denied.** The baseline native process attached
   and bound, then tried to discover `window` through ServiceManager. The
   system log recorded an enforcing `window_service` SELinux `find` denial for
   the untrusted app. The repair decodes the service map already supplied by
   `bindApplication`, retains its strong Binder references, and initializes the
   native cache before completing attachment. The final runs log
   `bound_services count=20 window=1` and successfully add their windows.
   Baseline evidence is in [baseline-debug-logcat.txt](evidence/baseline-debug-logcat.txt)
   and [baseline-debug-system-logcat.txt](evidence/baseline-debug-system-logcat.txt).

2. **This image expects a client-created surface.** With
   `com.android.window.flags.use_client_surface` enabled, the old `relayout`
   route returned no usable SurfaceControl. The repair creates the native
   client surface and supplies it through `IWindowSession.relayout2`. Both
   final runs log `client_surface=1` and display the expected pixels. The
   actual emulator library exports and the private C++ calling convention /
   object-lifetime audit are preserved under
   [evidence/private-abi-audit/](evidence/private-abi-audit/), including x86_64
   and AArch64 compiler probes. The AArch64 probes are ABI checks, not device
   execution evidence.

3. **Release reattachment did not replay a native activity launch.** The
   original release handoff reached native entry and binding, but framework
   cleanup left the old activity destroyed with a stale resumed reference.
   After giving normal replay a short opportunity, the native runtime now
   issues one `startActivity` Binder request for its own component with
   `NEW_TASK | CLEAR_TASK`. The final release run records result 0 and a new
   launch in the same PID. The baseline release log and activity dump remain
   in [baseline-release-logcat.txt](evidence/baseline-release-logcat.txt) and
   [baseline-release-activities.txt](evidence/baseline-release-activities.txt).

Supporting changes added native x86_64 builds and architecture checks, safe
long-fingerprint logging, pinned layout sources, and stronger run / pixel
validation. The tested layout settings are `toolkit_frame_rate_fields=true`,
`use_client_surface=true`, and `intent_creator_token_field=true`. They match
this image; they are not negotiated dynamically by retrying guessed layouts.

## Build and host validation

The repaired artifacts were built with the underlying Python SDK/NDK driver
(`tools/build_apk.py`). The retained Bazel wrapper was not separately rerun for
this repaired build; the original Bazel results describe the original input.
Both architecture reports record the following completed checks:

| Check | x86_64 | ARM64 |
| --- | --- | --- |
| SDK AIDL NDK generation and native compilation | Passed | Passed |
| Bootstrap ELF | ELF64 x86-64 `ET_DYN`, no interpreter | ELF64 AArch64 `ET_DYN`, no interpreter |
| Native executable ELF | PIE `ET_DYN`, `/system/bin/linker64` | PIE `ET_DYN`, `/system/bin/linker64` |
| All ELF load-segment alignments | 16,384 bytes | 16,384 bytes |
| APK manifest | Min / target 37, `hasCode=false`, native library extraction enabled | Same |
| DEX entries | None | None |
| Debug variant | Debuggable; includes `wrap.sh` | Same |
| Release variant | Not debuggable; no `wrap.sh` | Same |
| APK signatures and ZIP alignment | Both variants passed | Both variants passed |
| Emulator / device runtime | Both variants passed on the image above | Not performed |

The reports are [prebuilt/x86_64/build-report.json](prebuilt/x86_64/build-report.json)
and [prebuilt/arm64-v8a/build-report.json](prebuilt/arm64-v8a/build-report.json).
Their `runtime_validation: not-performed-by-build` field correctly describes
what the build driver does; the later x86_64 runtime evidence is recorded
separately. All four APKs use the same local development signing certificate,
SHA-256 `32dac263cde1f62d2f329bf4e0fccc40f5d74b44c03f633c31d9d7f69f948613`.

[The final host log](evidence/host-tests-final.log) records **23 Python tests,
74 bootstrap C++ checks, and 138 input C++ checks, all passing**. The Python
checks cover source locks, transaction generation, architecture matching, and
rejection of misleading or incomplete runtime evidence. Bootstrap tests
exercise real host fork/exec, sealed handoff records, FD inheritance, PID
validation, and wrapper PID bytes; those host tests alone do not prove Android
Binder survival. Input tests exercise Unix socket packets and acknowledgments;
the final emulator interaction tests additionally exercise Android's actual
input delivery.

## Delivered APK SHA-256 hashes

```text
7bdb723d3926aaea22a1a21add4f9991dd03f6f5a23ab89933057c4b394dd1a7  prebuilt/x86_64/android17-exec-debug.apk
11666c3efd7406e255bbde2667c81a87d2014c940b0d99c8bdb6d25eb3767c1e  prebuilt/x86_64/android17-exec-release.apk
9540ecea2ebdf594b5f006716c95938abf4c52c369c4df92dcc2583174ae9167  prebuilt/arm64-v8a/android17-exec-debug.apk
e20e8a8908e3928d226faef08b2025d1e0978919bd99493961d24020a8a02fd3  prebuilt/arm64-v8a/android17-exec-release.apk
```

These hashes match `TEST_RESULTS.json` and the corresponding build reports.
The x86_64 final run reports identify the same APK bytes. Raw run reports retain
the original build-machine APK paths; the delivered `prebuilt/` paths identify
copies of those unchanged bytes. The build reports also contain individual
native ELF hashes and full signing / manifest checks.

## Evidence integrity

SHA-256 of the principal evidence files at validation time:

```text
198106878cb1c85624c0f7c2e356b34951e96ea9922f8dfbf719412baabe2bfd  TEST_RESULTS.json
f21c57eb3c2ee955362a5b77b92408a55affd9782b1055258dbc5b3087080af2  evidence/debug-final/result.json
0543bc8cb79a9432c12d7ba5022e05ede68e0c4b3ff8e0f5ac19aca72b4d3284  evidence/debug-final/logcat.txt
f29d8c97b8521a16d771ae4b2f1cbae8ada4700befd2a97f2f608ac8632dd83d  evidence/release-final/result.json
d88b1458eb42a3feb3aeeae1e200d8b8eaf58f307beec2e47cbee362349ca3c7  evidence/release-final/logcat.txt
6d63daf8e6052eb34265cb49265f56f970f99f6442e0e5c907548416cc9142db  evidence/host-tests-final.log
2017a0e5c0386b586999efd52b6f2240e52124fdd015f340160d527fb6ed57d8  evidence/emulator/emulator-environment.json
4fefafd0dcddf54b31a0fef448083e7b77576d86a9ec97c14bfd92479c404290  evidence/emulator/selinux-after-tests.txt
26c1705c563876e6950663fd5e41099c1c0e83b6685aa0f090b9d95b0e222987  prebuilt/x86_64/build-report.json
f25f6c22cf618e2b0f1aa1c7d6a905cb7d0f05c2b76e57e20454cf9214d4d17c  prebuilt/arm64-v8a/build-report.json
5f4ec24ea2936cf423855bd7406d73a6e0cddff6404ade3fa3ed6608c2c6e98b  evidence/original/README.md
03ae0ff7aa719e55eb3e6ba4f5cd7839b15284663ec7740718646e9e785a0818  evidence/original/VALIDATION.md
f7d8e704798ad0b2bb693595c02b22b76857a517fd4449e7f89f70e1cf7784fe  evidence/original/build-report.json
```

## Limits of the result

This demonstrates one fixed activity and the tested launch, render, two-touch,
Back, and exit sequence on one native x86_64 Android 17 emulator image. It does
not establish ARM64 runtime behavior, physical-device behavior, compatibility
with other OEM/QPR images or flag combinations, long-running stability,
arbitrary configuration changes, or the rest of ActivityThread's responsibilities.
The framework wire formats, start-sequence access, retained Binder-FD handoff,
and private graphics C++ ABI remain version-sensitive implementation details.
The original server-created-surface build option and optional reflection route
were not part of these successful runs.
