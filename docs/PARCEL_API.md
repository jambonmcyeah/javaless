# Parcel frontend and backend contract

`sdk::os::Parcel<T>` is the SDK's public non-owning Parcel view. `T` is the same statically
selected provider composition used throughout the SDK, with
`backend::DefaultBackend` supplying the default. The frontend contains its selected
`T::Parcel` by value and exposes neither an `AParcel*` nor the implementation
view. Its error and code aliases intentionally re-export the types declared by
the selected component's public contract.

## Header and build boundaries

Parcel and Bundle follow the Android `os` subsystem. Their layers have separate
paths and namespaces:

| Header under `include/` | Role |
| --- | --- |
| `sdk/os/parcel.hpp`, `sdk/os/bundle.hpp` | Selected frontend APIs in `sdk::os` |
| `core/bundle_data.hpp`, `core/parcel_semantics.hpp` | Portable snapshot and reusable error values in `core`/`core::semantic` |
| `backend/contracts/os/parcel.hpp` | Neutral Parcel component and error concepts |
| `backend/contracts/os/parcel_codec.hpp` | Neutral typed codec and Bundle provider concepts |
| `backend/ndk/os/parcel.hpp` | Concrete public-NDK implementation in `backend::ndk::os` |
| `backend/android17/os/bundle_codec.hpp` | Versioned Bundle codec declaration in `backend::android17::os` |

`//:parcel_values` exports the portable Parcel value headers and depends only on
`//:core`. The contract targets consume neutral values; `//:sdk_parcel` exports
the frontend. Core has no dependency on SDK implementations. Concrete headers
belong to backend targets and selected application configurations; portable
contracts cannot import them. See [DIRECTORY_LAYOUT.md](DIRECTORY_LAYOUT.md) for
the complete layout and selection rules.

The component and codec contracts require the following operations:

| Contract | Responsibility |
| --- | --- |
| `backend::contracts::os::Parcel<View>` | Reference semantics, owning factories, one cursor, and all scalar/string/array reads and writes |
| `backend::contracts::os::ParcelProvider<T>` | The selected `T::Parcel` satisfies that complete contract |
| `backend::contracts::os::ParcelValue<Value>` | A complete, unqualified, non-array object value with nonthrowing destruction |
| `backend::contracts::os::ParcelCodec<Codec>` | A typed codec exports its own error payload class or variant |
| `backend::contracts::os::ParcelReadable<Value, T>` | The selected codec can read that value through this provider's Parcel |
| `backend::contracts::os::ParcelWritable<Value, T>` | The selected codec can write that value through the same Parcel type |
| `backend::contracts::os::BundleProvider<T>` | A complete Parcel provider also exports a valid Bundle value type |

All required operations are `noexcept` and return the specified
`std::expected` result where failure is recoverable. An implementation with a
throwing operation, mismatched error type, or incompatible result type is rejected
by the corresponding concept. These checks validate signatures; an implementer
must also preserve the cursor, lifetime, and ownership semantics below.

## Selecting an implementation

Only the application's configuration includes concrete backend headers. For a
Parcel-only artifact, its configuration can be:

```cpp
#pragma once
#include <backend/ndk/os/parcel.hpp>

namespace example {
struct Provider {
    using Parcel = backend::ndk::os::Parcel;
};
}

namespace backend {
using DefaultBackend = example::Provider;
}
```

Select that header with `JAVALESS_BACKEND_CONFIG`. A provider declares only the
components it supplies. `Backend<T>` accepts a provider with at least one valid
component; the Parcel frontend additionally requires `ParcelProvider<T>`, so it
cannot instantiate without a complete Parcel component. An unrelated component
is checked when its own frontend consumes it, without placeholder aliases.
There are no separately selected reader or writer types. `Parcel<T>` spells
`template<backend::contracts::os::ParcelProvider T = backend::DefaultBackend>`
directly, so the selected component requirement is visible at its declaration.

## Using the frontend

```cpp
#include <sdk/os/parcel.hpp>

using Parcel = sdk::os::Parcel<>;
using Error = sdk::os::ParcelError<>;

std::expected<std::int32_t, Error> round_trip() noexcept {
    auto parcel = Parcel::obtain();
    if (!parcel) return std::unexpected(parcel.error());

    Parcel borrowed = parcel->get();
    if (auto result = borrowed.write_int(42); !result)
        return std::unexpected(result.error());
    if (auto result = borrowed.set_data_position(0); !result)
        return std::unexpected(result.error());
    return borrowed.read_int();
}
```

The public operations follow Java Parcel's shared mutable cursor model, using
C++ names, explicit ownership, and typed failures. This API covers cursor
position, object-free byte import, integer/boolean/floating-point values,
nullable UTF-8 strings, and array operations. The NDK implementation performs Android's wire encoding
and string conversion. It does not provide Binder-object or file-descriptor
serialization through the byte-import interface.

`Parcel<T>` is a trivially copyable view. Copying or destroying it does not
create or destroy a native parcel. `obtain()` and `from_bytes()` return
`std::expected<core::owned<Parcel<T>>, ParcelError<T>>`; the owner must remain
alive for all operations through its views. An lvalue owner converts to the view
by value, or supplies it through `get()`. Const views can change the referenced
parcel's data and cursor; callers must serialize access.

Both the frontend and NDK view satisfy `core::Reference`, default-construct empty,
and provide empty-safe `void release() noexcept`. Only an owner or the holder
of a detached ownership obligation may call `release()`. To transfer ownership,
use `owned<T>::detach()` and explicitly adopt its returned view. Calling
`release()` on an ordinary borrowed copy would invalidate the still-live owner's
resource and violates the contract.

The frontend contains its backend view directly. A successful frontend factory
detaches the new backend owner and adopts the resulting frontend view. This
transfer needs no extra native allocation, retain, or cleanup. Parcel owners
remain move-only because the view has no infallible owning-copy hooks. There are
no markers, reflection helpers, or borrowing constructors.

## Cursor and error semantics

The frontend forwards every operation to the same backend Parcel view. A write
may grow the data; a later read observes its current extent. All borrowed copies
share the same native cursor. The NDK implementation keeps its checked bounded
cursor helpers for versioned compound decoders and legacy callers, but these
helpers are not associated types or independent capabilities of the provider
contract. The public view remains one pointer and gains no retained read state.

Seeking and skipping stay within the existing data. Rejected seek, bounds, and
allocation-limit operations preserve the original cursor. Native read failures
follow the backend's documented recovery behavior. Strings preserve the
difference between null and empty, and accept an explicit maximum byte count
to bound allocations. The default is one mebibyte, excluding the final NUL.

`sdk::os::ParcelError<T>` directly aliases `T::Parcel::Error`, and
`ParcelErrorCode<T>` names the actual type of that error's `code` field, without
requiring a redundant nested `Error::Code` alias. These are intentional exports
of the backend contract, so the frontend forwards them without a second wrapper
or conversion. A backend can use those public types internally or keep separate
private errors and map them into its exported error at the contract boundary.

Exported code types must satisfy the closed factory contract: named nonthrowing
factories return the code's own class, equality is nonthrowing, and public
integer construction/conversion and invalid default construction are rejected.
The shared code implements `constexpr` factories; runtime-only values remain
usable without demanding constant evaluation. Native status, cursor, and static
diagnostic text remain intact. The diagnostic text must outlive the error; the
NDK implementation uses static strings and does not allocate diagnostics.

## Array operations

The single Parcel contract includes both directions of every supported array
operation. A component missing a scalar or array read/write operation is
incomplete and is rejected when used as the frontend's template argument.

| Public method suffix | Element type |
| --- | --- |
| `int_array` | `std::int32_t` |
| `long_array` | `std::int64_t` |
| `float_array` | `float` |
| `double_array` | `double` |
| `byte_array` | `std::int8_t` |
| `string_array` | `std::optional<std::string>` on read; `std::optional<std::string_view>` on write |

Numeric and byte reads return `expected<optional<vector<Element>>, Error>`.
Writers accept `optional<span<const Element>>`. An absent optional encodes a
null array; a present empty vector or span encodes an empty array. String-array
elements separately preserve null strings and empty strings. For example:

```cpp
const std::array<std::int32_t, 3> values{1, 2, 3};
auto written = parcel.write_int_array(std::span<const std::int32_t>{values});
// After seeking to the saved position:
auto read = parcel.read_int_array();
```

Every array method accepts an explicit maximum element count, defaulting to
4096. String-array methods also accept a maximum UTF-8 byte count for each
string and an aggregate UTF-8 byte count; each defaults to one mebibyte. These
limits reach the selected backend unchanged. The NDK implementation validates
counts and padded extents before allocating numeric results. A string-array
failure can follow earlier successfully read elements; the error and shared
cursor retain the backend's actual failure position. The frontend adds no
rollback or extra native owner.

Array calls implemented by the native API live in
`src/backend/ndk/os/parcel_arrays.cpp`: numeric/byte array reads and writes,
the native allocation callbacks, and string-array writes. Shared array-length
preflight and string-array decoding live in
`src/backend/common/os/parcel_arrays.cpp`. They compose checked Parcel
operations without direct NDK calls or Android-version-specific layouts. In
particular, reading each string through the checked scalar operation preserves
the distinction between a malformed string and a valid null string.

Boolean arrays are not included in this capability yet. The scalar Boolean
operation remains available; this API does not imply a contiguous
`std::vector<bool>` buffer or a compatible Boolean-array view.

## Provider-selected typed codecs

Ordinary scalar and string operations remain on `Parcel<T>`. Typed operations
use that same public view:

```cpp
// Record is an actual value type supported by the selected provider's codec.
auto record = parcel.read<Record>();
if (!record) {
    // The error is the codec's exported type, possibly a variant containing a
    // transport error and a format-specific error. It is not normalized here.
    return std::unexpected(std::move(record.error()));
}
auto written = parcel.write(*record); // Available only if writing is supported.
```

The provider optionally adds an alias template:

```cpp
struct Provider {
    using Parcel = SelectedParcelImplementation;
    template<backend::contracts::os::ParcelValue Value>
    using ParcelCodec = SelectedVersionedCodec<Value>;
};
```

`SelectedVersionedCodec<Value>` is a codec selected by the composition, not a
runtime registry. Each supported specialization declares:

```cpp
using Error = ActualError;

static std::expected<ActualValue, Error> read(SelectedParcelImplementation&) noexcept;
static std::expected<void, Error> write(SelectedParcelImplementation&, const ActualValue&) noexcept;
```

Both signatures use this provider's exact `Parcel` component.
The returned or accepted value must equal the requested value type; no redundant
`Value` alias is required. `Error` is the actual exported
payload class or variant; errors and their code types still follow the project
error conventions. No common string-only error representation or backend error
constructor is required.

Read and write support are independent. A read-only codec omits `write`; its
frontend read remains available and writing is rejected by constraints. An
unregistered or incomplete codec, mismatched associated type/result, wrong
transport or throwing call is likewise unavailable. A provider exposing only
the ordinary Parcel operations
does not need a codec alias, a placeholder or a runtime unsupported stub.

Each typed operation passes a borrowed copy of the same backend Parcel to its
codec. Ordinary writes, typed writes, rewinding and typed reads share that
Parcel's mutable cursor. A compound decoder establishes any bounded frame it
requires inside its versioned implementation. The frontend exposes neither an
internal cursor helper nor the concrete Parcel pointer. A codec must not retain
references or pointers to its per-call view, and its returned value must not depend on that
temporary view's lifetime. Signature constraints cannot prove that obligation.

The typed declarations spell their requirements directly:
`template<backend::contracts::os::ParcelReadable<T> Value>` and
`template<backend::contracts::os::ParcelWritable<T> Value>`. Concept definitions themselves use
unconstrained parameters, as required by C++; their requirements belong in the
concept body. Genuinely generic standard-result aliases do not invent a Parcel
component requirement for their stored values.

The codec owns the wire format, limits, allocation policy, nesting rules and
failure cursor semantics. The frontend does not invent rollback or discard
native statuses. It forwards the exact expected result, including move-only
error payloads. Initial codecs use explicit safe internal limits; this hook
does not add a generic options framework.

`sdk::os::Bundle<T>` in `sdk/os/bundle.hpp` directly aliases an optional provider
association, `T::Bundle`, constrained by the named `BundleProvider` concept.
Providers without that association remain valid Parcel providers.
For a codec whose actual value is a nullable Bundle, the public request is
`parcel.read<std::optional<sdk::os::Bundle<T>>>()`. Exporting the type alone does
not install a codec or claim that writing is supported.

Version-specific Java Parcelable rules belong in the selected Android backend,
not in the shared frontend or primitive NDK wrapper. A codec returning `Value`
must actually materialize that value. A scan/skip operation that reports only
presence, length or selected fields is not a substitute for a full value codec.
No compiler ABI, opcode, generated-code frame or register bookkeeping is part
of this public extension.

## Build and verification boundaries

`//:sdk_parcel` provides the frontend headers; `//:backend_contracts` provides
the neutral component contract. The Android NDK implementation is
`//:ndk_parcel`. The host-only `//:parcel_frontend_test` and
`//:ndk_parcel_test` use the genuine vendored AOSP Parcel behind an NDK-shaped
test adapter. That adapter and vendored Binder do not enter the post-exec APK
dependency graph.

`//:ndk_parcel_arrays_test` checks arrays against genuine AOSP readers and
writers; `//:parcel_codec_test` checks the optional typed extension.
`//:android17_parcel_codecs` provides the initial read-only Java Bundle codec,
with `//:android17_bundle_codec_test` covering its supported values, limits and
failure semantics. See [ANDROID17_BUNDLE_CODEC.md](ANDROID17_BUNDLE_CODEC.md)
for its exact format scope and source provenance.

Host tests cover ownership, typed errors, cursor operations, malformed input,
encoding and optional codec dispatch over the same genuine AOSP-backed Parcel.
Codec tests also verify direction-specific codec support on the unified Parcel
component, exact error variants, move-only errors and constrained rejection of
invalid hooks. The small pair format in those tests is a test fixture, not an
Android Parcelable implementation. These checks do not establish device Binder
behavior or compatibility with a particular manufacturer's private framework
protocol.

## Generated version bindings

The typed codec hook can also select a generated backend wrapper. The planned
AIDL generator produces per-version C ABI records, LLVM type/member bindings,
and nonthrowing C++ wrappers together; device DEX analysis supplies the actual
marshaling behavior. Those implementation details remain behind the provider's
codec association. This Parcel change does not implement that generator or
claim support for another Android runtime version.
