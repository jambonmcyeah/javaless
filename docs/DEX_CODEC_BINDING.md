# DEX record binding and version targets

This is a pre-exec compiler facility. It binds an explicitly generated semantic
record to proved field dataflow in verified DEX methods. It produces owned native
compiler IR; it does not execute DEX after exec, export a runtime interpreter, or
move SDK/native Parcel responsibilities into compiler support.

## Responsibility split

| Owner | Responsibility |
| --- | --- |
| Common generated schema | Canonical record/field identities and exact reader/writer entry name/descriptor from the selected generation target and projection evidence. |
| Common DEX catalog | Retain and verify image bytes through the pinned AOSP loader; expose owned method, reference and code-item data with bounds/provenance. No Android-version class/method vocabulary. |
| Common decoder | Check instruction/payload bounds before exposing AOSP typed operand accessors. Its adapted width algorithm retains its upstream provenance; that source origin is not an Android target-selection rule. |
| Common record analyzer | Bounded register/dataflow proof, helper delegation, exact semantic field matching, primitive type compatibility, proved literals, complete source identities and owned-plan validation. |
| Versioned DEX target | Platform/semantic identity, Parcel owner, accepted root entry names/signatures/input slots, and the finite native-equivalent primitive operation table. |
| Runtime frontend/backend and stable C ABI | Separate facilities. This binder neither imports a native Parcel implementation nor owns call budgets, resource retention or C ABI error translation. |

The common paths are `src/backend/common/os/bootstrap/dex/` and
`src/backend/common/os/bootstrap/parcel/codec_dex_binding.*`.
Android 17 selects `backend::android17::os::detail::CodecDexTarget` from its
`os/bootstrap/parcel/codec_dex_target.hpp`. No compatibility aliases place common
catalog or member identities back in the version namespace.

## Declared target contract

`CodecDexTarget<T>` requires exactly one operation:
`T::binding() noexcept -> CodecDexTargetBinding`. It may run at runtime; constant
evaluation is not required. The returned metadata borrows strings and operation
storage that must outlive the binding/validation call. The common leaf receives
those immutable values, not a backend vtable or a callback that bypasses proof.

`CodecDexTargetBinding` names all required fields:

| Field | Meaning |
| --- | --- |
| `identity` | Semantic profile identity retained in every owned plan; change it when the declared primitive equivalences change. |
| `platform` | Exact platform accepted from the generated schema. |
| `parcel_descriptor` | Exact DEX owner of the primitive calls admitted by this target. |
| `reader`, `writer` | Independent optional `CodecDexEntryBinding` capabilities. An absent direction is not inferred from the other. |
| `operations` | Bounded span of `CodecDexOperationBinding` records. |

Each entry binding declares `name`, full `descriptor`, `input_words`,
`parcel_input_word`, and an optional `flags_input_word`. Inputs count incoming
DEX words relative to the instance receiver at slot zero. The current generic
analyzer supports one Parcel reference and at most one `int` flags input; either
order is supported. It checks that the declared signature, word count and slots
agree and do not overlap. Other entry shapes require an explicit analyzer
extension; they are rejected rather than approximated.

Each primitive binding declares operation `role` (read or write value), exact
`name` and full `descriptor`, the Java `value_descriptor`, and `CodecWireEncoding`.
The current analyzer supports virtual instance zero-argument reads and one-value
void writes. Wide Java values consume two register words. It validates complete
signature/encoding agreement and rejects duplicate or malformed operations before
reading source methods. The encoding categories are private compiler IR, not SDK
categorical values or a runtime bytecode stream.

The Android 17 target owns its `Landroid/os/Parcel;` vocabulary, `readFromParcel`
and `writeToParcel` entry shapes, primitive names/aliases and String8/String16
semantics. These are explicit version assumptions. A method reference alone does
not prove that an arbitrary vendor replacement of Java Parcel preserves its
primitive behavior; target admission and wire evidence remain required.

## Root and helper proof

The requested root method must match **both** the generated record's exact
reader/writer metadata and the selected target's admitted entry. Matching an
owner and a plausible signature alone is insufficient. Common code does not
supply a fallback entry name, hard-code the Parcel owner, or silently rearrange
arguments.

The catalog verifies each DEX image before any table/code-item accessor is used.
Binding checks the instance register/input/outgoing metadata and decodes through
the bounded AOSP adapter. Receiver, Parcel and optional flags values are seeded
at the target-declared incoming slots. Helpers must retain the same receiver and
exact signature and receive the proved Parcel/flags values at those same slots.
Recursion and excessive delegation fail. No source-order or sample-value guess
can replace an explicit field identity.

Linear moves, supported narrowing, constants, field loads/stores and declared
primitive calls can produce a plan. Unsupported branches, exception-dependent
flow, calls, object values and unproved vendor writes are recoverable typed
binding failures. An extra device-only read is an explicit discarded wire step;
an extra write requires a literal proved by actual DEX instructions. Read success
does not manufacture a valid writer default.

A plan owns its schema and target identities, exact root/helper member identities,
full archive/entry/SHA-1 source identities, and proved ordered wire steps. It has no
live DEX/LLVM pointer. `validate_codec_record_plan<Target>` rechecks schema/target,
entry, field/type and source identity consistency before native lowering. That
structural validation is not a substitute for obtaining the original source from
the verified catalog or establishing the selected target's primitive equivalences.

## Boundaries and evidence

Common bootstrap facilities may depend on AOSP DEX and LLVM/LLD. SDK, NDK and
post-exec runtime code may not import those compiler dependencies or common
bootstrap headers. Common compiler code may not import a versioned Android
backend. The source-boundary regression tests enforce these paths separately;
moving a file into `common` does not waive the runtime restrictions.

The focused synthetic tests use the real bounded decoder, exercise malformed
bytecode/IR and ownership of source data, and include a second **test profile**
with a different platform, Parcel owner and primitive/entry names. That profile
places the writer's flags before its Parcel input and exercises helper forwarding,
unknown/malformed target metadata, exact root admission and independent reader
capability. It is not an invented supported Android backend.

The authorized framework corpus separately verifies JAR/DEX hashes before binding
Rect readers and writers through the real AOSP catalog. This proves field dataflow
for those exact files, not an on-device Binder round trip, a Java-generated Parcel
oracle, or compatibility with an untested Android version. The old interpreter/
bootstrap caller graph remains separately scoped review work; its consumers are
updated to canonical common types without claiming that the move completes that
audit.
