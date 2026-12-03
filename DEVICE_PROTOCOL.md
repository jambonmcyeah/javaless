# Device-derived Binder transaction numbers

## Why this update exists

The user-provided log from the previous ARM64 release showed successful native
entry in `mode=handoff`, followed by a failure in `attachApplication`. The
framework reported `unbroadcastIntent` and the `BROADCAST_STICKY` permission.
The POC had sent its pinned transaction code **29**, but that number selected a
different operation on this phone. This is a transaction-number mismatch, not
evidence that the app needs permission to send sticky broadcasts.

The observed phone fingerprint was:

```text
Nothing/Metroid/Metroid:17/CQ2A.260522.002-CP2A.260605.016/2609242115:user/release-keys
```

That log also establishes that the earlier release reached the native executable
on this phone. Start-sequence capture and exec were not the failing stage in
that run. Its later Binder and rendering stages were not validated.

## What the release bootstrap captures

While still in the existing NativeActivity callback, the bootstrap reads
**28** actual `Stub.TRANSACTION_<method>` integer fields through direct JNI.
For example, it reads `android.app.IActivityManager$Stub.TRANSACTION_attachApplication`.
Each value already includes `FIRST_CALL_TRANSACTION`; it is used without an
additional offset. Every operation is captured by name, rather than applying a
single assumed shift to all numbers.

The same step checks **18 outgoing Java method signatures**: the 17 active
outgoing operations plus the retained legacy `relayout` option. These checks
include `attachApplication(IApplicationThread, long)` and
`finishAttachApplication(long, long)`. They use the real platform names, not the
local `*Null` aliases from the generated NDK subset.

| Direction | Interfaces covered |
| --- | --- |
| Outgoing requests | `IActivityManager`, `IActivityClientController`, `IActivityTaskManager`, `IWindowManager`, `IWindowSession` |
| Incoming callbacks | `IApplicationThread`, `IWindow`, `IOnBackInvokedCallback` |

A missing, denied, invalid, or incompatible required field/signature stops the
bootstrap with a named error. It does not fall back to the old numeric table.
The existing hidden-API policy is respected; no exemption, policy change, or
reflection fallback is introduced by this capture.

## Sealed memfd → exec → read-only mmap

The bootstrap puts the captured integers into the **512-byte, version 2**
handoff record, alongside the PID, UID, start sequence, Binder keepalive FD
numbers, and build fingerprint. The record contains a versioned, ordered
28-entry protocol table; it contains no JNI references or pointers.

The producer writes the record to a non-CLOEXEC memfd and seals it against
writes, growth, shrinking, and further seal changes. After same-PID exec, the
native launch parser verifies all four required seals with `F_GET_SEALS` before
mapping, rejecting an unsealed handoff. It maps the FD using `PROT_READ` and
`MAP_PRIVATE`, copies and
validates the record, then unmaps it. It checks format/schema versions, size,
padding, identity, required entries, and duplicate numbers within each
interface. The runtime installs the resulting immutable table before starting
Binder workers. The handoff FD can then close; the separate Binder keepalive
FDs remain open.

Outgoing calls and incoming dispatch now use that installed table. Small native
wrappers replace the generated NDK proxy calls that embedded fixed numbers, so
the change also reaches `attachApplication`, lifecycle reports, and window
session creation. No VM is started or called after exec, and no Java companion
process is retained.

## Validation and phone-candidate status

Both x86_64 and ARM64 APK variants were rebuilt successfully. The host suite
passed **23 Python tests, 90 bootstrap checks, 67 mapping checks, and 138 input
checks**. Both-target strict syntax checks passed for the bootstrap and native
call replacements. The signature literals were also independently compared
with the pinned AIDL declarations.

**The ARM64 release is a candidate for retesting on the Nothing device. Its
successful launch and rendering have not yet been established on that phone.**
The updated x86_64 release passed the emulator interaction test in PID 4158,
preserving PID and start sequence 83 across exec. It captured all 28 codes,
checked all 18 outgoing signatures, imported the sealed handoff, and used the
bootstrap table. Two touches produced teal → purple → teal, with 73,868 matching
pixels at each stage; Back was accepted and the native process exited with code
0. The debug regression also passed in PID 4447 using its pinned table. Current
reports are `evidence/device-map-release-final/result.json` and
`evidence/device-map-debug-final/result.json`; see [VALIDATION.md](VALIDATION.md).
The emulator reported `remapped=0`, so this validates capture and handoff on that
image, not the Nothing phone’s distinct method numbers.

## Collect the next phone result

After installing the candidate and launching it, capture the bootstrap/native
logs:

```sh
adb logcat -d -v threadtime -s ExecAppBootstrap:V ExecApp:V
```

The new build should log one `event=framework_transaction` per captured method,
then `event=framework_transactions_captured count=28 ... outgoing_signatures=18`.
After `EXEC_BEGIN` and `event=native_entry`, look for
`event=framework_protocol source=bootstrap`, `event=attach_returned`,
`event=native_bound`, and the window/launch/rendering events. A
`BOOTSTRAP_FAILED` message identifies an unavailable field or signature before
exec. Preserve the log through the first error; a later error may expose a
different layout incompatibility.

If the app remains on the launch screen or repeatedly restarts, stop it with:

```sh
adb shell am force-stop dev.execapp
```

## Limits

Correct method numbers and Java argument types do not establish compatible
Parcelable contents, AIDL oneway flags, enabled framework feature layouts, or
private native graphics ABI. Those still depend on the reviewed framework
generation and require actual device testing. An emulator run with unchanged
numbers validates the capture/handoff path but cannot establish compatibility
with every vendor's framework changes.

The **debug wrapper remains pinned to the bundled AOSP numbers**. It executes
before the platform Java application entry point and has no pre-exec Java
context from which to capture this table. The device-derived path is the
release NativeActivity handoff.

Implementation: `src/platform/android17/bootstrap/bootstrap.cpp`,
`src/platform/android17/common/framework/framework_protocol.*`, `src/platform/android17/common/handoff/bootstrap_state.*`,
`src/platform/android17/runtime/framework/framework_calls.*`, and the native runtime/window dispatchers.
