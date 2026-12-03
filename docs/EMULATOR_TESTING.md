# Android emulator runtime checks

CI runs host tests and builds APKs; emulator runtime checks are local runs.
The retained smoke script exercises the **arm64-v8a APK on an ARM64 Android 17
guest**. Both the bootstrap DSO and the replacement executable must be AArch64
ELF files. The guest must report `uname -m=aarch64`, primary ABI `arm64-v8a`,
API 37, and no NativeBridge. The test never substitutes an ARM APK running on
an x86 Android image.

## Host and guest architecture

The retained smoke script expects a Linux x86_64 host. The official Linux Android
Emulator package currently contains x86_64 host binaries; Google does not publish a
Linux ARM64 SDK emulator package. GitHub's hosted ARM64 Linux runners also
do not expose nested KVM. An ARM64 runner label alone therefore does not supply
a working accelerated Android ARM64 emulator.

The script uses the official package's `qemu-system-aarch64-headless` engine with
TCG software emulation and the complete official
`system-images;android-37.0;default;arm64-v8a` image. It explicitly selects
`-qemu -machine virt`: upstream selects that machine on ARM64 hosts, while the
engine's x86-host default selects the older `ranchu` machine without the PCI
devices needed by this image. The ordinary SDK launcher rejects this
cross-architecture combination, so the script invokes the packaged engine
directly. This is a slower, experimental emulator configuration, not a claim
of officially supported cross-architecture acceleration.

Boot and application startup each have a finite thirty-minute deadline. Input
and screenshot transitions have separate bounds. Longer time limits accommodate
TCG; they do not remove success milestones, accept restarts, hide crashes or
ANRs, or replace screen evidence with log messages. The script retains
diagnostic output on failure; CI neither invokes it nor uploads emulator evidence.

Relevant upstream documentation and implementation:

- [Android Studio Linux system requirements](https://developer.android.com/studio/install#linux)
- [Android Emulator command-line options](https://developer.android.com/studio/run/emulator-commandline)
- [Emulator machine selection in `android-qemu2-glue/main.cpp`](https://android.googlesource.com/platform/external/qemu/+/refs/heads/emu-master-dev/android-qemu2-glue/main.cpp)
- [GitHub runner maintainers on ARM64 nested KVM availability](https://github.com/actions/runner-images/issues/14062)

## What the smoke script verifies

Before launch, `.github/scripts/run-emulator-smoke.sh` hashes the APK, matches
it against the current build report, and audits the two native images extracted
from that exact APK. The replacement executable is checked again using the
shared `verify_runtime_engine` audit: its `DT_NEEDED` entries and full unstripped
symbol table must contain no compiler, VM, interpreter, vendored Binder, or
vendored support implementation.

After exec, Parcel operations belong to our SDK's Parcel implementation and
the platform NDK APIs it wraps. AOSP `libbinder`, `libutils`, and `libbase` are
allowed in bootstrap and host comparison fixtures only. They must not be
statically absorbed into the replacement executable, dynamically linked there,
or used as a runtime fallback when the SDK fails. Bootstrap success alone is
not proof that the post-exec SDK path works.

`tools/run_device.py` verifies a single replacement process, the bootstrap
handoff, every required runtime milestone, displayed pixels, two input round
trips, accepted Back, and clean exit. It also requires
`event=generated_codec_roundtrip type=android.graphics.Rect status=ok` from
that replacement process after its native-entry event. The integration emits
this only after loading the inherited module, executing its typed generated
writer and reader against SDK Parcel, and checking field equality and exact
consumed size. Runtime failures stay failures even if a later process restarts.

Artifacts include the source commit, APK checksum, ELF and dependency audit,
host/guest architecture, emulator and image package versions, boot output,
logcat, screenshots, and the collector's structured result. A passing host test
or a configured workflow is not a successful emulator run; report success only
when that particular revision's artifact contains successful runtime evidence.
Emulator success also does not establish physical-device or vendor-specific
compatibility.
