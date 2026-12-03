# AIDL native codec generation

`generate` uses the pinned AOSP frontend and the owning normalized model to
produce three synchronized outputs:

| Output | Contents | Used by |
| --- | --- | --- |
| `<unit>.h` | Fixed-width C records, explicit borrowed views, exact native entry declarations, schema identity | Bootstrap and replacement process |
| `<unit>.hpp` | Named `noexcept` C++ calls returning `std::expected`, runtime schema identity and entry names | Android backend callers |
| `<unit>_llvm.hpp` | Semantic field/method identities, target `sizeof`/`alignof`/`offsetof`, LLVM type construction | Bootstrap compiler only |

The `aidl_bindings` rule in `defs.bzl` declares all three outputs in one Bazel
action. Its `srcs`, `imports`, semantic schema files and semantic evidence must
include the complete input closure. The generator reads local declared inputs;
it does not fetch source or recover imports from an undeclared checkout.

The CLI hashes the actual resolved source documents. A SHA-256 schema identity
also covers the source revision, frontend revision, normalized types, field
defaults, Binder and Java identities, directions, output-array length records,
oneway behavior and separately supplied semantic projections. Unit and canonical
names are encoded injectively in `javaless_codec_v1_` C symbols. This C prefix is
an ABI collision boundary; C++ namespaces remain `backend::android17::os`.

## ABI and wire semantics

Generated records contain fixed-width scalars and borrowed C views. They contain
no `std::string`, `std::vector`, `std::expected`, Java object or LLVM object.
Nullable records use pointers. Dynamic sequences use a pointer and signed
32-bit size, with `-1` representing null. Fixed arrays retain every dimension.
Unions use an explicit tag and a C union. The internal C ABI exposes numeric enum
representations; it is not a replacement for public backend factory-class APIs.
String array/list elements preserve Java null strings with size `-1`, separately
from the container's nullability. Record array/list elements currently use
nonnullable C values; a null record element must fail explicitly during lowering
or decoding rather than becoming a zero-filled record.

The request record retains `in` and `inout` values and an explicit requested-size
field for each `out` dynamic array. Reply records retain return and `out`/`inout`
values. Each method gets separate read/write request entries and, unless it is
oneway, separate read/write reply entries. Source method IDs exclude the Binder
transaction offset and are never presented as discovered device transactions.

The binding metadata distinguishes arrays from Java string, typed and value
lists. It also retains typed defaults so a compiler can preserve older sized
Parcelable behavior. Unsupported complex defaults remain explicitly marked;
lowering must reject a selected unsupported operation rather than replacing its
defaults with zero. AIDL structured records use sized framing, while standalone
`read_value`/`write_value` entries represent a Parcelable body. The native
compiler applies typed-object presence framing at nested use sites.

The LLVM binding builder constructs actual LLVM types, validates each C record
size, alignment and member offset using the selected target `DataLayout`, and
constructs the exact status-returning function types. A layout mismatch is a
typed failure. No host offset is assumed to be an Android offset, and no C field
offset is used as a Parcel byte offset.

## Declaration-only Parcelables

An opaque declaration such as `parcelable Rect;` does not declare fields.
Emission rejects it by default. `allow_external_codecs` may retain an explicitly
unresolved typed pointer requirement, but creates no empty record codec.

`EmitOptions::semantic_records` supplies a separate
`SemanticRecordProjection`: exact canonical and Java identities, typed fields,
framing and provenance with SHA-256 input identities. Only an existing opaque
declaration can be resolved this way. The CLI accepts `--semantic-schema` AIDL
records through the same genuine parser, a separate `--semantic-include` root
and `--semantic-revision`, plus `--semantic-evidence` for reference DEX inputs.
Using structured AIDL syntax to describe this projection does not imply sized
Parcel framing: semantic projections default to unframed and opt in using
`--sized-semantic-record` when supported by evidence.

Production projections use `semantic_projection` on the Bazel rule. The
`generate_projection` wrapper verifies the manifest's immutable upstream AIDL
revision/blob/hash, semantic source hash, exact reference framework and DEX
hashes, and expected Java field identities before invoking the C++ generator.
It rejects unsupported DEX method shapes and mismatched build provenance.
The existing actual AOSP parser checks the field declarations against those
manifest expectations; the wrapper contains no parallel AIDL parser.

The `android17_rect_codec_bindings()` macro in
`build_defs/android17_codecs.bzl` supplies the pinned production Rect inputs.
Its runtime `android17_rect_abi` target contains only generated C/C++ headers;
the separate `android17_rect_llvm` target belongs to bootstrap.

The projection establishes semantic fields, not device wire order. DEX analysis
must still bind those fields and verify each selected read/write implementation
independently. A descriptor mismatch, unresolved field type or missing evidence
is a failure, not permission to rename a field or infer a vendor default.

## Calls and lifetimes

Generated C++ calls accept the exact typed native entry pointer and a
`CodecCall`. The loaded module resolves entries once; wrappers perform one
ordinary native function call and preserve the original operation in errors.
`schema_id` and `operation_symbols` are available from the C++ output without
including any compiler or LLVM header.

Decoded views and acquired native resources borrow the context's bounded
storage. Keep its `core::owned<CodecCall>` owner alive while using them. Any
failure, explicit reset or release ends those lifetimes. Wrappers do not reset
implicitly, because doing so could invalidate earlier decoded input before a
subsequent write. Reset deliberately between independent calls, or use separate
contexts when results must remain alive together.

## Checks

`//tests/aidl_codegen:emitter_test` checks determinism, provenance, actual Android
source differences, opaque requirements, explicit projections, malformed model
rejection and recursive reference/value distinctions. `generated_c_test`
compiles the actual output as C17. `binding_test` constructs real LLVM types for
the generated fixture closures, checks native function signatures, preserves
array directions/defaults/oneway metadata, and rejects ABI and field-offset
mismatches. Generated headers are also compiled using both genuine Android NDK
targets. These checks establish source and ABI behavior; device DEX execution
and Binder round trips are separate integration evidence.
