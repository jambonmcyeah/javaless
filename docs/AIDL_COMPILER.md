# AIDL-driven native Parcel compiler

## Scope and current state

The compiler has a source-schema generator, device DEX analysis, LLVM native
code generation, a versioned C Parcel bridge, and a loader that survives the
exec boundary. Its first application integration is `android.graphics.Rect`:
bootstrap binds its fields to the actual device DEX, emits its reader and writer,
and transfers their sealed ELF to the replacement process. Framework Rect reads
and window `surfaceInsets` writes use those generated entries.

The older native reader compiler still handles the unmigrated
`ApplicationInfo` and `Configuration` paths. It is not a fallback for failed
typed Rect compilation. An unsupported device layout fails with an explicit
diagnostic. Each revision's Android build and emulator results must be reported
separately; source integration and host execution do not establish Android
runtime compatibility.

The generator must work with separately pinned Android source versions. The
current runtime integration is Android 17. Android 16 and Android 17 AIDL
fixtures exercise source-version differences without claiming Android 16 runtime
support. SDK frontends remain independent of either version.

The source frontend and normalization stage are implemented. The host-only
`//tools/aidl_frontend:frontend` loads the pinned AOSP parser and validates every
discovered source document, including imported declarations that no root uses
directly. `//tools/aidl_codegen:model` converts that resolved AST to owning
project values through `normalize(const Schema&, SourceSet)`. Both Android 16
and Android 17 fixtures exercise the same implementation.

The three emitters are implemented together in `//tools/aidl_codegen:generate`.
The `aidl_bindings` rule produces synchronized C declarations, C++ wrappers and
LLVM binding metadata as ordinary Bazel action outputs. The compiler and runtime
targets are separate so no generator, DEX object, LLVM library, LLD library or
vendored Binder implementation is needed after exec.

## Three inputs with different responsibilities

| Input | What it establishes | What it does not establish |
| --- | --- | --- |
| Versioned AOSP AIDL and its import closure | Interface and method identity, argument directions, declared types, nullability, structured fields, enum/union alternatives and source method IDs | A particular vendor's transaction numbers or the fields of a declaration-only Java Parcelable |
| A resolved semantic schema for declaration-only Parcelables | The named, typed Java values a compiled SDK operation exposes | The byte positions or field order in a device's Parcel |
| The running device's framework DEX | Actual Java method signatures, field accesses, control flow, Parcel operations and vendor additions | Permission to silently rename fields, guess defaults or reinterpret a different semantic type |

AIDL is authoritative for its declared API. For example, `parcelable
ApplicationInfo;` supplies an identity but contains no fields. Such a declaration
must produce an explicit external-schema requirement. Its missing fields cannot
be recovered by changing the AIDL generator's language mode or manufacturing a
native header.

For a typed C++ projection of a declaration-only class, the build must also
provide a versioned semantic schema extracted from the selected reference DEX
(or another explicitly supported, pinned source). Device DEX analysis then binds
that projection to the actual device. Until that extra schema is available, the
type remains a typed opaque requirement or generation fails; it never becomes
an empty successful codec.

## Reuse the AOSP frontend

Use the selected AOSP AIDL lexer, parser, import resolver, type resolver and
validator. The pinned compiler source is
[`9a94664f74536bf28010207fd1804b04c6435e2c`](https://android.googlesource.com/platform/system/tools/aidl/+/9a94664f74536bf28010207fd1804b04c6435e2c/).
The integration calls `android::aidl::internals::load_and_validate_aidl` and
consumes its resolved AST. Existing Java/C++/NDK/Rust output generators are not
dependencies of our frontend library.

Use Java-language validation for framework sources: unstructured Java
Parcelables do not necessarily declare a native `ndk_header`. This validates the
source language; it does not generate Java or add Java to the replacement
process. Bazel owns lexer/parser generation and declares the imported files and
parser-tool inputs explicitly.

Our adapter returns an owning `Schema` through `std::expected`. AST references
are valid while that schema lives. The generator converts them once to a small
project-owned model; no AOSP AST object is retained after exec.

Normalization owns declaration identities, nested relationships, method and
argument metadata, evaluated constants, annotations and source diagnostics. Its
declarations have canonical-name order and stable indices independently of
input/import order; requested roots retain caller order. Values remain valid
after the source `Schema` is destroyed. Array defaults preserve each dimension,
and floating-point values come from the upstream evaluator rather than its
rounded display string. String and character constants retain upstream literal
syntax; the model does not claim to decode their text.

Opaque declarations produce explicit `ExternalCodecRequirement` entries. Generic
opaque declarations retain formal parameter names and actual type arguments;
annotated formal parameters currently return a located `unsupported_type` error
because this model does not represent their constraints. Other unsupported,
unresolved or invalid values also return a typed `NormalizeError`; no replacement
layout or empty successful codec is invented.

`SourceSet` is caller-supplied provenance. Normalization copies those identities;
it does not fetch sources or verify a caller's content hashes. The build remains
responsible for supplying and checking pinned inputs. Normalize a given `Schema`
sequentially: upstream constant rendering uses mutable evaluation caches and
temporary array-element views, even though the adapter accepts a const schema.

## One model, three generated outputs

The normalized model preserves semantic identity independently of both C memory
layout and Parcel wire layout. It includes qualified type names, nesting,
declared fields, method signatures, parameter directions, nullability and
explicit requirements for unsupported or externally described types. A separate
wire plan records framing that cannot be represented by request/reply fields
alone.

Generate these outputs together from the same model:

1. **C ABI declarations.** Request/reply records, structured values, typed
   external-codec requirements and per-operation function signatures. Records
   use fixed-width scalars and explicit views; no C++ container or exception ABI
   crosses this boundary.
2. **LLVM binding code.** LLVM type construction, argument/member identities,
   function signatures and typed member access construction. Field indices and
   layouts are generated, not duplicated in handwritten per-interface code.
   LLVM's target `DataLayout` is checked against the generated C layout compiled
   for the same target. A host layout is never assumed to describe a different
   target.
3. **C++ wrappers.** Named, nonthrowing operations, typed request/reply values,
   ownership and `std::expected` error handling. The wrappers use the same
   generated declarations and report the original semantic operation in errors.
   They are not a second source of transaction numbers or field definitions.

Outputs are deterministic, identify their input revision/schema and are normal
Bazel action outputs. Generated output is not checked into a `prebuilt`
directory. A change to a source schema regenerates all three outputs together.

### Method and Java identity

Keep AIDL's method ID separate from the Binder transaction-code offset and from
the runtime-discovered transaction code. A source ID is not proof of a vendor's
transaction assignment. Preserve oneway behavior; do not invent a reply path
for a oneway method.

The request contains `in` and `inout` values; the reply contains the return value
and `out`/`inout` values. This is not the whole wire contract: an `out` dynamic
array sends its requested length in the request even though its contents are
only returned in the reply. Declared nullability and Java proxy calling
semantics are separate: a nullable annotation does not prove that a generated
proxy accepts a null output-array argument. The wire model still distinguishes
negative/null lengths from zero-length arrays.

The method plan also preserves reply exception/status framing and Parcelable
write flags: output/return objects can be written with
`PARCELABLE_WRITE_RETURN_VALUE` even when request objects use zero flags. These
details must not be inferred from a record's fields after generation.

Derive Java identities from the resolved type structure and validated Java
lowering rules, not by replacing every dot with a slash. Nested classes use
`$`; AIDL enums use their primitive backing type in Java; union alternatives do
not correspond to equally named Java storage fields. The Binder interface
descriptor and JVM class descriptor are different identities.

Primitive and enum values used as generic arguments have boxed Java identities
(for example, `Box<int>` has an `Integer` argument). Their enclosing method
descriptor still uses erased `Box` identity, while the model retains the actual
AIDL type arguments. Primitive arrays retain their Java array descriptors.

### DEX binding

The generated binding description identifies the declaration, method signature,
parameter or result position, and field/type identity expected by the SDK.
DEX analysis tracks Parcel operations and their data flow to those identities.
The current binding implementation accepts bounded straight-line methods and
verified helper delegation. It rejects branches, loops, recursive delegation,
state-dependent readers, mutating writers, and unsupported calls; it does not
flatten those behaviors into a guessed layout. Neither source field order nor
a field's name alone is sufficient evidence of a wire offset.

Required fields must bind unambiguously with compatible types. Missing,
ambiguous or unsupported operations produce a diagnostic identifying the AIDL
declaration and DEX method. Vendor-only values may be consumed on reads without
becoming SDK fields when their behavior is understood. Writing vendor fields
requires a proven default and compatible control flow; zero is not a universal
default. Read and write analysis are separate capabilities.

Both the binder and native compiler validate a `CodecRecordPlan`. The validation
checks the method and field identities, source DEX provenance, instruction
locations, semantic coverage, wire encodings, compatible scalar widths and
literal defaults. Supplying a plan directly does not bypass these checks.

### Implemented native values and explicit limits

| Value or operation | Behavior |
| --- | --- |
| Scalars and enums | Fixed-width C representation; native wire operations preserve the declared underlying type. |
| Strings | UTF-8 C views, translated by the SDK to the required Parcel string encoding; DEX `String8` operations remain distinct from `String16`. |
| Nullable values | Null string/array views and optional record pointers remain distinct from empty values. String array and string list elements retain nullability. |
| Structured parcelables | Checked size framing, declared tail defaults, and skipping of appended unknown fields. |
| Semantic projections | Named fields require independent verified device read/write plans; source member order does not determine wire order. |
| Unions | Checked discriminant and typed alternative storage. Unknown tags fail. |
| Arrays and lists | Packed primitive arrays, string arrays/lists, supported typed lists, fixed and multidimensional arrays, and supported tagged primitive list values. Counts, dimensions and element budgets are checked. |
| Binder and parcel file descriptors | SDK/NDK transport with call-owned decoded resources and failure cleanup. |
| Request and reply bodies | Argument directions, output-array lengths, reply status headers and oneway behavior. Interface tokens and discovered transaction codes remain transport responsibilities. |
| Field defaults | Supported scalar, string, null and fixed-array initialization. String defaults use the same bounded, call-owned storage as decoded strings. |

A raw Java `FileDescriptor` has no equivalent public NDK transport in this
compiler and is rejected; `ParcelFileDescriptor` has an implemented codec.
Declaration-only parcelables without a semantic projection, unsupported complex
defaults, and unsupported tagged list elements return an unavailable capability.
A null typed-list record element is rejected when the generated by-value C
representation cannot express it. These cases never produce empty successful
codecs. The compiler can select a subset of named operations when a schema has
both available and unavailable capabilities.

The generated output-array request writer requires a nonnegative requested
length. A reader accepts the canonical null marker only when the original
argument is nullable. This distinguishes the Java proxy's calling behavior from
the wire reader's ability to represent null; values below the null marker fail.

## Native functions and the exec boundary

Before exec, the bootstrap analyzes device DEX, uses the generated binding code
to emit specialized LLVM functions, links them with embedded LLD and validates
the resulting ELF. The generated functions expose a C ABI with typed record
parameters and an explicit per-call context. Named C bridge functions provide
the supported Parcel operations and bounded temporary storage.

The bridge delegates to the shared NDK Parcel implementation. It does not expose
LLVM, DEX objects, a register machine or a general opcode dispatcher. Errors
record the operation and source location and return an explicit status. C++
wrappers turn this into the declared `std::expected` result. C ABI views have
documented lifetimes; successful decoded values cannot outlive their storage,
and failed calls must release acquired native resources.

The generated ELF is placed in a sealed, inherited memfd. After exec, the native
process loads it using `android_dlopen_ext` with
`ANDROID_DLEXT_USE_LIBRARY_FD`, validates its schema/ABI identity and resolves
the typed entry points once. No bootstrap pointer crosses exec. The native
functions call only the allowlisted project C bridge and system/NDK APIs.
LLVM, LLD, AOSP DEX and the vendored Binder implementation are not linked into
the replacement process.

The loader verifies the complete bounded ELF structure, architecture, schema
identity, imports, exports, relocations, memory permissions and seals before
loading. The typed modules have no `DT_NEEDED` dependency, constructors, TLS or
IFUNCs. Their named C imports are resolved from the replacement executable's
explicit bridge exports. Generated code is never reconstructed after exec.

`CodecCall::create` returns `std::expected<core::owned<CodecCall>, CodecError>`.
The context borrows its Parcel and owns decoded storage and native resources.
Views expire on reset, failure or release; callers needing simultaneous results
use separate contexts. Depth, steps, element counts, allocation counts, retained
bytes, string bytes and resource counts are bounded. A failure is sticky until
reset, and the diagnostic preserves the original SDK Parcel error rather than
reclassifying it into a second frontend code vocabulary.

An Android-version backend calls its generated C++ operation wrappers directly.
The SDK frontend still calls its selected backend statically. Dynamic loading is
confined to the device-generated native-code boundary; it is not a virtual
backend mechanism or an interpreter.

## Build and use

`build_defs/android17_codecs.bzl` declares the production Rect source and
semantic projection. The projection manifest pins both the original AOSP
declaration and the authorized reference evidence. The original opaque AIDL
remains intact; its separate semantic schema supplies the four named fields.

The important targets and entry points are:

| Stage | Target or entry point |
| --- | --- |
| Parse, normalize and emit | `//tools/aidl_codegen:generate`, through `aidl_bindings` |
| Production generated Rect declarations | `//:android17_rect_abi` |
| Production LLVM binding metadata | `//:android17_rect_llvm` |
| Bind a device method | `bind_codec_record(schema, type, role, method, catalog)` |
| Compile selected native operations | `compile_native_codecs(schema, plans, selected_operations)` |
| Bootstrap compiler library | `//:android17_codec_compiler` |
| Runtime C bridge | `//:android17_codec` |
| Runtime ELF validation and loading | `//:android17_codec_module`, `CodecModule::load` |
| Host production-schema fixture producer | `//:codec_rect_fixture` |

Bootstrap seals the emitted artifact and transfers its description plus file
descriptor in the version-six handoff. Descriptor ownership is validated before
adoption, and failure restores inheritance flags. The replacement process
requires the static generated schema identity, resolves both Rect entries once,
and performs a write/read through `sdk::os::Parcel<Android17Backend>`. Only a
successful value and exact-consumption check emits
`event=generated_codec_roundtrip type=android.graphics.Rect status=ok`.
The emulator collector requires that milestone from the replacement process
after native entry, followed by the ordinary application and input milestones.

## Review and validation gates

1. **Source frontend and fixtures:** build the real AOSP parser adapter; accept
   valid Android 16/17 and synthetic declarations; reject malformed imports and
   type/method errors. Verify pinned upstream bytes.
2. **Schema and generated declarations:** compare genuine version differences;
   test nested Java identities, enum/union lowering, directions, array length
   metadata and explicit opaque-schema requirements. Compile generated C and
   C++ output. Unsupported inputs must fail with useful diagnostics.
3. **LLVM binding agreement:** check function types and generated record
   offsets/sizes on host and the Android targets. Exercise the generated
   adapters with real LLVM; string matching alone is not code-generation proof.
4. **DEX-to-native behavior:** execute emitted native modules against genuine
   AOSP Parcel fixtures, with independent expected wire bytes, malformed inputs,
   nulls, limits and known vendor additions. Bind actual methods from the
   authorized framework corpus. Read and write capabilities are reported
   independently. A DEX fixture is not a Java-generated Parcel oracle or a device
   IPC capture; identify that additional evidence separately when available.
5. **Runtime migration:** update ELF import/export validation and memfd loading
   together with the compiler ABI. Validate ownership, error propagation and
   post-exec dependency boundaries before migrating runtime callers.

The checked-in [AIDL fixtures](../tests/aidl/README.md) establish source
provenance and acceptance by the SDK's upstream AIDL executable. The frontend,
normalizer, emitters and LLVM binding suites exercise genuine Android 16/17
source differences, import closure, Java identity, C memory layout and malformed
metadata. Generated C headers are compiled as C, independently of the C++ tests.

`//:codec_native_compiler_test` emits, seals, loads and executes native functions
against the genuine host AOSP Parcel adapter. It covers nontrivial records,
declared defaults, strings and null elements, arrays, unions, method bodies,
Binder status headers and failure budgets. `//:codec_bridge_test` separately
checks SDK transport, ownership and original error preservation.

`//:codec_dex_corpus_test` verifies the authorized framework JAR and DEX hashes
before binding actual Rect methods. The aggregate `//:host_tests` also runs
ClientTransaction fixtures through a Rect module emitted from each verified
framework, and tests all three sealed module descriptors across a real exec.
Its ClientTransaction transport is a test-only fake; the separate native and
bridge tests use the genuine host Parcel implementation. None of those host
adapters is included in the APK.

Run the full CI target set for a release candidate, including the native
compiler, loader, corpus and aggregate host tests. Android CI builds ARM64 by
default, adds x86_64 when requested manually, and audits the replacement binary.
Emulator runtime checks are
separate local runs, described in [EMULATOR_TESTING.md](EMULATOR_TESTING.md).
Keep exact revision, APK checksum and runtime evidence with the reported result.
