# Versioned AIDL source fixtures

These inputs exercise the real AOSP AIDL frontend with two independently
resolvable platform source sets and small synthetic edge cases. They contain
original AIDL sources, provenance and validation results. Generated C++, Java
bindings and prebuilt outputs are not checked in.

## Platform sources

| Fixture | Upstream tag | Resolved frameworks/native commit |
| --- | --- | --- |
| `android16` | `android-16.0.0_r1` | `2827a4a16b0340ecd07c2d5a6c89991799b362bb` |
| `android17` | `android-17.0.0_r1` | `ae266dcb706d083868578cfedce381ef44488a07` |

Each root preserves the canonical `android/os/` package paths from upstream
`libs/binder/aidl`. Its seven-file closure is sufficient to resolve
`IServiceManager.aidl` without framework stubs or invented imports:

- `IServiceManager` and the oneway `IClientCallback` / `IServiceCallback` interfaces.
- The `ConnectionInfo`, `ServiceDebugInfo` and `ServiceWithMetadata` records.
- The `Service` union, which imports `ServiceWithMetadata`.

The Android 16 interface has 16 methods. Android 17 adds the nested structured
parcelable `IServiceManager.CallerContext` and `checkServiceAccess`, whose AIDL
method ID is 16. This supplies an actual source-version difference for nested
type discovery, signatures and method numbering. The remaining six source files
are byte-identical between these revisions; they remain present in both roots
so each version resolves independently.

Use one version root at a time:

```text
input:        tests/aidl/android17/android/os/IServiceManager.aidl
include root: tests/aidl/android17
```

The selected AIDL frontend accepts these paths directly through
`load_schema(input_files, include_roots)`. Do not combine both roots in one
schema: they intentionally contain the same qualified platform type names.

[source-lock.json](source-lock.json) records the requested tags, resolved commits,
upstream paths, immutable source URLs, byte lengths, SHA-256 hashes and Git blob
identities. Every imported file is unchanged and was checked against its pinned
Gitiles directory-tree blob ID. The original Apache-2.0 headers are retained.
[NOTICE.AOSP](NOTICE.AOSP) is the unchanged frameworks/native `NOTICE`, identical
in both selected revisions.

## Synthetic cases

Synthetic files identify themselves in their first comment and use the
`jl.fixture`, `jl.model` or `jl.imports` packages. They are test declarations, not Android APIs or replacement
framework schemas.

| Include root | Inputs and purpose | Expected result |
| --- | --- | --- |
| `fixtures/positive` | `IExercise`, `Packet`, `Mode`, `PayloadChoice` | Accepted |
| `fixtures/opaque` | `IOpaqueCarrier`, declaration-only `OpaquePayload` | Accepted by the parser; an opaque codec/layout remains necessary |
| `fixtures/negative` | `IBadType` | Reject unknown type |
| `fixtures/negative` | `IUnresolvedImport` | Reject missing import |
| `fixtures/negative` | `IDuplicateIds` | Reject duplicate explicit method IDs |
| `fixtures/negative` | `INullablePrimitive` | Reject nullable primitive scalar |
| `fixtures/normalization` | `IShapes`, `Shape`, `Outer.Token`, `Box`, `IOneWay` | Preserve nested Java names, fixed arrays/defaults, generic arguments, explicit IDs, directions and oneway semantics |
| `fixtures/normalization` | `AnnotatedBox` | Parser accepts; normalization rejects unrepresented formal-parameter constraints |
| `fixtures/import_validation` | `IImports` with unused `Broken` import | Reject unresolved type in imported source even though the root does not use it |

All roots in the table are relative to this directory. The positive closure
covers primitive fields, strings, nullable strings and primitive arrays,
structured records, an enum with explicit values, a union, nullable record
arguments, `in` / `out` / `inout`, a oneway method and nonconsecutive explicit
method IDs. `IExercise` uses IDs 0, 3, 7, 9 and 12, before the Binder
`FIRST_CALL_TRANSACTION` offset.

AIDL does not permit `@nullable int` with the selected compiler. The valid cases
therefore use nullable arrays of primitives; the scalar spelling is an explicit
negative case. The opaque declaration is kept in its own valid parser group so
a generator can test its unsupported/custom-codec policy without obscuring the
fully structured positive closure. An AIDL declaration alone does not provide
the Java Parcel layout of an opaque class.

## Validation

The installed SDK Build Tools 37.0.0 `aidl` accepted all **20 valid inputs**
(14 original platform files and 6 synthetic files), and rejected all **4
intentional failures**. Each invocation used `--lang=java -Werror` with only its
fixture include root. The generated Java output confirms 16 service-manager
method IDs for Android 16, 17 for Android 17, and the Android 17 nested
`CallerContext` class. No generated output is retained here.

Example reproduction, from the repository root:

```sh
"$ANDROID_HOME/build-tools/37.0.0/aidl" \
  --lang=java -Werror \
  -Itests/aidl/android17 \
  -o /tmp/javaless-aidl-fixture-output \
  tests/aidl/android17/android/os/IServiceManager.aidl
```

[validation.json](validation.json) records the compiler binary hash, invocation
template, individual accept/reject results and observed generated method IDs.
It is evidence for AIDL parsing, validation and the upstream Java generator.
The project frontend, C++ emitter and LLVM mapping must run their own tests
against these same sources. These fixtures do not demonstrate Binder IPC,
device behavior, OEM compatibility or the private Parcel layout of other
framework classes such as `ApplicationInfo`, `Configuration` or `Bundle`.

The later normalization/import-closure fixtures are project-authored additions
and are not included in that historical SDK validation count. Run
`bazel test //tests/aidl/frontend:frontend_test //tests/aidl/codegen:normalize_test`
to exercise the real frontend and normalized model, including these additions.
All fixture inputs are declared through `//tests/aidl:inputs`; no fixture claims
to provide a replacement Android API or a device Parcel layout.
