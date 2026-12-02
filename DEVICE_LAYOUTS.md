# Installed-framework Parcel layouts

The new bootstrap derives native readers from the framework installed on the
device. It currently covers the `ApplicationInfo` constructor body and the
complete `Configuration.readFromParcel` body. Discovery and compilation happen
before `execve`; the replacement process runs native code and app-owned C++
Parcel helpers.

## Why the original decoder lost alignment

Android's private framework Parcelables commonly use handwritten, ordered
`writeToParcel` and reader methods. A field name or API level is not a wire
schema. The platform writer and reader on one build agree with each other;
our old fixed native reader could disagree with both.

The framework JAR supplied for diagnosis contains two additional unconditional
`ApplicationInfo` integers immediately after `privateFlagsExt`, an optional
extension helper, a final Boolean, and a trailing `Configuration` integer. The
two early integers alone move all subsequent fields by eight bytes relative to
the old profile. The log's rejected string length at byte 276 is consistent
with that loss of alignment. The log alone does not identify the exact source
field that occupied the rejected word.

The supplied framework is a test input, not a runtime profile. Production code
does not select fields by manufacturer, model, fingerprint, or those added
field names. The user-authorized Nothing and Pixel framework JARs are committed
under `tests/frameworks/`, with hashes and provenance, so host and CI tests can
exercise the same compiler inputs. Extracted DEX files and complete ROM images
are not separate repository inputs.

Useful upstream references:

- [AOSP ApplicationInfo](https://android.googlesource.com/platform/frameworks/base/+/refs/heads/main/core/java/android/content/pm/ApplicationInfo.java)
- [AOSP PackageItemInfo](https://android.googlesource.com/platform/frameworks/base/+/refs/heads/main/core/java/android/content/pm/PackageItemInfo.java)
- [AOSP Parcel](https://android.googlesource.com/platform/frameworks/base/+/refs/heads/main/core/java/android/os/Parcel.java)
- [Stable AIDL and structured parcelables](https://source.android.com/docs/core/architecture/aidl/stable-aidl)
- [DEX format](https://source.android.com/docs/core/runtime/dex-format)
- [LIEF Android formats](https://lief.re/doc/latest/tutorials/10_android_formats.html)

The AOSP links explain the mechanism. The device's readable DEX definitions,
resolved helper methods, and public writers provide the installed layout.

## Bootstrap pipeline

1. Capture the existing framework `ApplicationInfo` and `Configuration` objects.
2. Discover the effective boot classpath. Read bounded `classes*.dex` entries
   through the platform's public ZIP APIs and parse them with LIEF. Requested
   classes respect boot-classpath precedence, including shadowed definitions.
3. Analyze the supported normal control flow of the reader methods. Keep
   values that control presence branches, lengths, and loops. Inline proven
   helper bodies and resolve concrete virtual helper dispatch before exec.
4. Resolve static gates and stable constructor-created helper objects through
   exact member requests. Never replace incoming scalar fields with values
   sampled from the bootstrap object.
5. Require the same extracted program and resolved dependencies for actual,
   independently default-constructed, and copied objects.
6. Compile the extracted operations with LLVM for the APK's baseline native
   architecture. Emit one ELF function, then extract its text only if it has
   no code relocations or additional function sections. No object linker or
   compiler is needed in the replacement process.
7. Serialize all three objects with their actual public `writeToParcel`
   implementations. Require exact consumption and equal values, bounds, and
   step counts from both the bootstrap reference reader and generated code.
8. Seal the native artifacts in the handoff and call `execve`.

Public `Object.getClass` and supported `Class` metadata queries are resolved
through JNI before exec. The compiler requires a retained bootstrap receiver
or an exact class literal with its defining loader; an object arriving from
a Parcel cannot be substituted with a startup sample. This avoids compiling
ART implementation fields such as `Class.primitiveType`, while preserving
the prohibition on freezing ordinary primitive instance fields. Metadata
dependencies use semantic values, so probe equivalence does not depend on
temporary JNI handle identities.

Finite writer probes are a cross-check, not a proof of arbitrary Java program
equivalence. The extractor accepts a bounded set of reader operations and
rejects unsupported reachable behavior. It does not treat a coincidentally
matching total Parcel size as sufficient evidence.

## What survives exec

Handoff v4 contains a 512-byte identity/transaction header and a bounded native
artifact bundle. Each of its two images carries an architecture, ABI version,
entry offset, register count, diagnostic labels, native machine code, and an
accidental-corruption checksum. It carries no DEX, LLVM IR, Java object
reference, pre-exec pointer, or interpreted reader instruction stream.

The replacement process verifies the handoff seals and artifact boundaries,
writes each code image to an unmapped memfd, applies all four immutable seals,
and maps it read/execute. It never creates a writable executable mapping or
patches text after loading. Mapping sizes use the runtime page size.

Each native function receives a fresh frame and a table of this executable's
own C++ Parcel helper functions. This handles ASLR without saving addresses
from the old process. Reads remain bounded and use the public NDK Parcel
transport; Binder capabilities stay with the existing native service-map
decoder. Native branch and arithmetic instructions enforce execution budgets
and value checks directly.

LIEF and LLVM are linked only into `libbootstrap.so`. The reference interpreter
is used only before exec and in tests. The replacement `libnative_app.so` has no
LLVM, LIEF, WASM runtime, or reader interpreter dependency. Its existing Android
platform dependencies, such as `libbinder_ndk`, remain part of the application.

Current AOSP policy provides application JIT execution support, but executable
mapping permission must still succeed on the installed device. Discovery tries
the generated code before exec, and installation checks the mapping again
after exec. A mapping failure is reported explicitly.

## Incoming fields and outgoing defaults

An incoming unknown field must still be consumed in its exact wire order. Its
value can be discarded only after preserving anything needed for subsequent
branches, counts, or helper calls. Supplying a default in place of that read
would leave the Parcel cursor at the wrong position.

For a future adaptive **writer**, extra fields should inherit the defaults of
the installed class's constructor. These defaults are not necessarily zero:
for example, a constructor may initialize a Boolean to true or an integer to
a sentinel. Known AOSP fields then receive the app's intended values. This
change implements adaptive incoming readers; it does not claim that every
outgoing WindowManager payload already follows that future writer policy.

## Supported scope and explicit limits

| Area | Current behavior |
| --- | --- |
| ApplicationInfo | Derives the constructor body, including PackageItemInfo; native caller retains squash-reference validation |
| Configuration | Derives its reader and WindowConfiguration; publishes window bounds only after the complete reader succeeds |
| Extra scalar/string/array fields | Discovered through supported reader operations, without an OEM field table |
| Presence/count-controlled flow | Preserved in generated native branches and bounded loops |
| Concrete extension helpers | Resolved and analyzed when reachable; unavailable or unsupported implementations fail discovery |
| Unknown Java operations | Rejected when reachable by the supported normal control-flow analysis |
| Styled CharSequence and nonempty complex lists | Remain outside the supported wire subset and fail explicitly |
| Stripped/unreadable or unsupported DEX | Explicit pre-exec failure; no guessed fallback profile |
| Other framework payloads and private graphics ABI | Existing implementation and source-layout settings still apply |
| Phone compatibility | Requires successful discovery, Android execution, and device validation; API 37 alone is not a guarantee |

The packaged debug and release APKs both use NativeActivity discovery. The old
wrapper route is retained only for manual experiments and is not a fallback
when discovery fails.

## Diagnostics and validation

Pre-exec logs use `ExecAppBootstrap` and report class sources, compiled sizes,
dependency traces, and each actual/default/copy writer probe. Progress is sent
to logcat immediately, including before operations that might block; it is not
held until discovery returns. Records named `event=framework_layout_stage`
include `stage`, `phase=begin` or `phase=end`, and elapsed times. End records
also include `duration_ms`; they mean the operation's scope ended, not that the
operation succeeded. The existing result/error records establish success.

Compiler failures report the failing method and DEX instruction offset,
followed by the inlined caller chain. Read the explicit `BOOTSTRAP_FAILED`
record before interpreting an unmatched stage from a subsequent launch:
different process IDs are separate attempts.

The stages cover initial JNI snapshot reads, boot-classpath discovery, probe
object creation, class/archive/DEX reads, LIEF parsing, reader extraction,
LLVM generation and mapping, public-writer serialization, oracle validation,
and handoff creation. Metadata identifies the current class, archive, DEX
entry, and byte count without dumping object values or DEX contents. Retained
diagnostics are limited to 128 lines, while live progress has a separate
4,096-line budget and an explicit limit marker. Post-exec logs use
`ExecApp`; `event=framework_layouts execution=native_aot` reports installed code
sizes. A schema hash is diagnostic only; probe equivalence compares complete
programs and dependency traces.

Collect both tags when testing a GitHub CI APK:

```powershell
adb logcat -d -v threadtime -s ExecAppBootstrap:V ExecApp:V AndroidRuntime:E NativeActivity:V linker:E libc:E
```

If the last message is `framework_transactions_captured`, the bootstrap has
finished discovering transaction numbers and is entering layout discovery.
That does not establish whether the next operation is computing, blocked, or
about to fail. The last unmatched stage-begin record narrows that question.
For a debuggable APK, Android Studio's native debugger can also pause the app;
`thread backtrace all` in its LLDB console captures the native stacks. A direct
`adb shell debuggerd -b` invocation may require root on a production phone.

Host checks cover malformed artifacts, seals, executable mapping permissions,
fresh helper tables across a real exec, control-flow extraction, native Parcel
diagnostics, live progress ordering and bounds, and native/reference execution
agreement. The committed framework corpus is part of the default host/CI test
run. Its smoke tests use synthetic feature gates and are deliberately labeled
as code-generation checks. They cannot establish the actual phone's extension
state or replace a device writer/reader round trip.

Use the [CI workflow](https://github.com/jambonmcyeah/javaless/actions/workflows/ci.yml)
for the heavy LLVM/Android builds and their APK artifacts. A successful host or
APK build does not by itself prove launch, drawing, touch, or Back on a device;
`tools/run_device.py` collects those separate runtime checks.
