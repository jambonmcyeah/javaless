# Android 17 Java Bundle decoding

The Android 17 backend provides a read-only codec for a bounded subset of Java
`Bundle` values. It returns an owned C++ snapshot through the ordinary public
`Parcel::read<Value>()` operation. It does not skip unsupported objects and
report them as decoded values.

## Provider and public API

The named `backend::android17::Android17Backend` composition selects the stable
NDK Parcel implementation, `core::BundleData`, and the versioned codec. An
artifact can select it in its configuration header:

```cpp
#pragma once
#include <backend/android17/android17.h>

namespace backend {
using DefaultBackend = android17::Android17Backend;
}
```

With that header selected by `JAVALESS_BACKEND_CONFIG`, consumers use only SDK
headers:

```cpp
#include <sdk/os/bundle.hpp>
#include <sdk/os/parcel.hpp>

auto read_bundle(sdk::os::Parcel<> parcel) noexcept {
    return parcel.read<std::optional<sdk::os::Bundle<>>>();
}
```

A narrower provider may supply only `Parcel`, `Bundle`, and the constrained
`ParcelCodec<Value>` association; it need not advertise Audio or HardwareBuffer.
The existing test configuration in `tests/backends/android17_bundle/config.hpp`
illustrates that subset. The concrete declaration is public at
`backend/android17/os/bundle_codec.hpp`; decoding and wire assumptions remain in
`src/backend/android17/os/bundle_codec.cpp`. The neutral snapshot lives in
`core/bundle_data.hpp`. Frontend code depends only on the provider contract and
selects a codec through that association.

`std::nullopt` represents a null Bundle. A present `BundleData` owns its ordered
entries, nullable UTF-8 keys and recursively decoded values. Copies remain valid
after the source Parcel is released. This ordinary C++ data type is not a native
resource view or a generated compiler ABI structure. No size, field offset or
binary representation of `BundleData` is part of the protocol contract.

## Supported values

| Java value | Snapshot alternative |
| --- | --- |
| Null, including a typed null string, array or Bundle | `std::monostate` |
| String | `std::string` containing NDK-converted UTF-8 |
| Integer / long | `std::int32_t` / `std::int64_t` |
| Float / double / boolean | `float` / `double` / `bool` |
| Nested Bundle | `BundleData` |
| Integer array | `std::vector<std::int32_t>` |
| String array | `std::vector<std::optional<std::string>>` |

Null arrays and empty arrays remain distinct. Null string-array elements and
empty strings remain distinct. Java ArrayMap's nullable keys are preserved;
duplicate keys are rejected without rearranging the returned entries.

All other value tags return `BundleErrorCode::unsupported_type()` with the tag
and absolute Parcel position. This includes Binder objects, arbitrary
Parcelables, Serializable values, lists, maps and currently unimplemented array
types. Native `BNDN` Bundle encoding returns `unsupported_encoding()`. There is
no Bundle writer or Configuration decoder in this change. Configuration's
existing discovered-layout/compiler path is unchanged.

## Versioned framing and provenance

The codec follows the repository's pinned `android-17.0.0_r1` snapshots from
frameworks/base commit `94b4c163b7dfe5ce3607f7bb8456f9573f7de57d`:

- [BaseBundle.java](../src/backend/android17/os/protocol/source/BaseBundle.java),
  Git blob `4231b6dfca54cc3987f5c926ac73355d588ff019`:
  `writeToParcelInner` and `readFromParcelInner` define the frame.
- [Parcel.java](../src/backend/android17/os/protocol/source/Parcel.java),
  Git blob `ddb905096c15ee0d8c5b2615e71dfdec1741b3ee`:
  value tags, `writeArrayMapInternal`, string representation and boolean semantics.
- [android17-lock.json](../src/backend/android17/os/protocol/android17-lock.json)
  records the upstream source URLs and selected snapshot identities.

A canonical null Bundle consists of length `-1`; an empty Bundle consists of
length `0`. Neither has a magic word or trailer. A nonempty Java frame contains
its length, `BNDL` magic and an ArrayMap payload. The length counts only payload
bytes. The `mHasIntent` boolean follows that payload and is outside the length.
`BundleData::has_intent` preserves this observed flag; it does not prove that an
Intent object was decoded. Java and NDK boolean readers treat any nonzero word
as true. Other negative lengths and unaligned lengths are rejected.

These framing assumptions live only in the Android 17 implementation. A future
Android backend must choose its own codec from its source/runtime evidence;
the neutral snapshot is not a claim that the wire format is identical across
versions or vendors. This change does not implement the separately proposed
AIDL-generated structs, LLVM type mapping, compiler-call ABI or typed wrappers.

## Bounds and failure behavior

The decoder uses the shared NDK reader's `bounded(end_position)` view for each
payload. All views share the native Parcel cursor. A child cannot read its
parent's trailer or a following argument. Each payload must be consumed exactly;
unexplained trailing payload bytes are an error.

| Bound | Limit |
| --- | --- |
| Encoded payload per Bundle frame | 1 MiB |
| Actual nested Bundle levels | 16 |
| Entries plus array elements across the whole decoded tree | 4,096 |
| Decoded UTF-8 content across all keys and string values | 1 MiB |
| Accounted C++ storage across the decode | 2 MiB |

Storage accounting includes entry and array capacities, string capacities and
terminators, and duplicate-key index storage. It deliberately counts inline
string storage conservatively. It is a bound on accounted decode storage, not
an exact allocator-overhead or process-resident-memory limit. Native string
conversion and array reads also receive explicit count/UTF-8 limits. Unexpected
allocation exceptions terminate at the nonthrowing boundary, consistent with
the repository's ordinary allocation policy.

The result's error is `std::variant<ndk::ParcelError, BundleError>`. Transport
and NDK conversion failures retain their original typed error. Bundle framing,
unsupported values, duplicate keys and decoder limits use the format error.
On failure, the codec restores the cursor to its entry position. If that restore
itself fails, the restore error is returned. Successful decoding leaves the
cursor immediately after the entire Bundle, including a nonempty frame's trailer.

## Validation and limits of the evidence

The focused test passed **168 checks** against the existing genuine AOSP Binder
host library through the shared NDK adapter. Fixtures use native Parcel writers
following the pinned Java framing. Checks cover decoded values and independent
snapshot lifetime, null/empty distinctions, unsupported tags, malformed and
truncated frames, duplicate keys, nested bounds, cross-frame reads, aggregate
item/UTF-8 limits and cursor rollback. Both source snapshots match their locked
Git blob identities.

The codec and public frontend call also compile against the actual API 37 NDK
headers for **arm64 and x86_64**, with the selected Clang 21 toolchain in C++26
mode and warnings treated as errors. The exact commands and source identities
are recorded in [the validation record](../evidence/android17-bundle/validation.json).
These are host behavior and target compilation checks. They do not establish
Java-process round trips, device/OEM compatibility, a complete Bundle API or
runtime support on another Android version.
