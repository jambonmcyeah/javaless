# Android 17 protocol subset

The interface numbers and Parcelable formats here are pinned to AOSP
`android-17.0.0_r1`. `android17-lock.json` records the original source paths,
Git blob hashes, zero-based AIDL method IDs, and actual Binder transaction
numbers. The generated C++ constants include `FIRST_CALL_TRANSACTION`; explicit
method IDs in `.aidl` files do not.

Run `python3 tools/generate_protocol.py --verify-only` to validate the bundled
source snapshots. Run it with `--aosp /path/to/aosp --verify-only` to validate
the same files in a complete checkout; a `frameworks/base` checkout also works.
Without `--verify-only`, it regenerates the thin AIDL files and
`protocol_ids.h`. It rejects source drift instead of silently adapting the
numbers to a different release whose Parcelable formats may differ.

The thin interfaces retain the platform's original Binder descriptors. An
interface reference and `IBinder` have the same strong-Binder wire encoding, so
the attachment and window-session methods can use `IBinder` without requiring
the entire framework AIDL dependency graph. They are compiled with the SDK's
real `aidl --lang=ndk` backend.

The `*Null` methods are a deliberately narrower wire subset. Their `*Absent`
integers represent the original Java Parcelable or CharSequence presence
markers, and **must always be zero**. Use `null_calls.hpp` instead of passing
these slots directly. The SDK 37 Java AIDL backend was also checked: a null
CharSequence argument writes a single zero marker before omitting its payload.

## Client transaction decoder

`src/backend/android17/app/runtime/client_transaction.cpp` parses the ordered Android 17
`ClientTransaction` Parcelable list. It owns Binder references returned in
events and checks bounds, class names, presence markers, inheritance flags,
and full argument consumption. It does not scan the bytes for a later item or
claim an unframed unknown Parcelable can be skipped.

The decoder implements a plain first launch, start, resume, pause, stop, destroy, and
top-resumed changes. A separate window decoder handles the window transaction
items. It includes Android 17's optimized `ComponentInfo`, squashable
`ApplicationInfo`, String8 fields, and the `BaseBundle` trailing `mHasIntent`
value. The two source-defined `Intent` feature-flag layouts are tried as
complete structured parses; an ambiguous result is rejected.

The initial activity deliberately has no clip data, profiling payload, scene
transition payload, pending results/new intents, split dependencies, Java
shared libraries, unaligned-native-library records, or spanned labels. A
nonempty unsupported payload causes a diagnostic failure. Additional activity
transaction classes also fail explicitly. This is a limited native runtime,
not a general substitute for `ActivityThread`.

An unsuccessful decode may expose an observed launch prefix for diagnostics.
Callers must execute **no events** unless `DecodeResult.complete` is true.
Incoming Parcel storage is not retained. The entry position is restored on
return, allowing independent logging or inspection.

## Lifecycle execution

`src/backend/android17/app/runtime/sdk_lifecycle.cpp` adapts framework state requests to the portable
`ActivitySession`. Its paths follow `TransactionExecutor` and
`TransactionExecutorHelper` from the same `frameworks_base_commit` recorded in
`android17-lock.json`. The additional complete sources and their hashes are
recorded in `lifecycle-sources-lock.json` and checked by
`tests/test_lifecycle_sources.py`.

A request can require intermediate application callbacks. For example,
created-to-paused runs start, resume, pause; created-to-stopped runs start,
resume, pause, stop. The AOSP shortcut from already-started to stopped runs
only stop. The adapter stops on the first failed callback and returns its
error before the backend sends the requested framework report. It does not
send separate reports for intermediate callbacks. AOSP's restart path maps to
the SDK's existing start callback after stop; a separate public `on_restart`
callback is not currently exposed. Reusing a destroyed session is rejected.

The `StartActivityItem` wire layout accepts a non-null activity Binder followed
by a null `SceneTransitionInfo` presence word. Its non-null scene payload,
unexpected trailing fields, and truncated fields fail explicitly. This
specific private layout is source pinned; it is not discovered from OEM DEX
like the ApplicationInfo and Configuration readers. Destroy reports follow
the pinned item's `finished` flag.

## Application binding and service capabilities

`decodeBindApplicationServices` reads the exact `IApplicationThread.bindApplication`
prefix through its `Map<String, IBinder> services`. It reuses the ApplicationInfo
and Configuration codecs, accepts only the empty provider/instrumentation setup
used by this APK, and handles CompatibilityInfo and CameraCompatibilityInfo from
the additional snapshots pinned by `bind-sources-lock.json`. Java `Parcel.writeMap`
uses a count followed by typed String/IBinder values; the decoder verifies these
tags, bounds, and duplicate names and retains strong Binder references.

The native main loop seeds the platform service cache before acknowledging the
binding. This follows ActivityThread's `ServiceManager.initServiceCache(services)`
behavior. In particular, Android 17's SELinux policy can allow use of the passed
WindowManager capability while denying a fresh `service_manager find` for
`window`. The runtime uses the supplied reference and leaves that policy intact.

The binding decoder explicitly validates only this prefix, not the unused later
arguments. A failure publishes no service references. It never searches raw bytes
for a handle or a map-like pattern. The rest of the incoming Parcel is released
normally after the Binder callback.

## Same-process activity recreation

`activity_restart.cpp` makes one `IActivityTaskManager.startActivity` request only
when the release handoff has bound but received no launch after its replay grace
period. The source lock verifies AIDL method ID `0` / Binder transaction `1`.
The request uses the newly registered `IApplicationThread`, its own package and
explicit NativeActivity component, and `NEW_TASK | CLEAR_TASK`. Android 17's
`ActivityStarter.complyActivityFlags` clears that matching task for reuse and
adds the replacement activity. This repairs the stale activity left by
`ActivityManagerService.attachApplicationLocked` cleaning up the previous thread.

The `Intent`, `ComponentName`, and `Uri` writers follow the already pinned source
snapshots. In particular, Intent's text fields are String8, ComponentName's fields
are String16, null embedded extras use Bundle length `-1`, and the final creator
token marker exists only when `android.security.prevent_intent_redirect` is on.
`EXECAPP_INTENT_CREATOR_TOKEN_FIELD=1` is the default and matches the tested image;
there is no post-mutation layout probing. Arguments after the Intent are normal
AIDL values, including `0` presence markers for null ProfilerInfo and options.

The task-manager lookup uses the normal `PlatformBinder::service` path. Unlike
`window`, `activity_task` is not one of Android 17 r1's 22 common bind-time cached
services; a regular service-manager lookup is therefore expected for that name.

`source/` contains upstream reference snapshots, including Java serialization
implementations. They are schema references only: none is compiled into the
APK, and the APK contains no application Java/Dex code. Their original AOSP
license headers are retained. Host source-provenance and transaction-ID tests
are in `tests/test_protocol.py`; actual device behavior still requires the
Android 17 integration checks described in the project README.
