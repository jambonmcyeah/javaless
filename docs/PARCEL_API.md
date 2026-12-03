# Parcel frontend and backend contract

`jl::os::Parcel<T>` is the SDK's public Parcel owner. `T` is the same statically
selected provider composition used throughout the SDK, with
`jl::DefaultBackend` supplying the default. The frontend contains its selected
`T::Parcel` by value and exposes neither an `AParcel*` nor a backend owner.

The component contracts live in `include/javaless/backend/parcel.hpp`:

| Contract | Responsibility |
| --- | --- |
| `jl::backend::Parcel<Owner>` | Move-only ownership, fallible construction, and the backend error domain |
| `jl::backend::ParcelReader<Reader, Owner>` | Bounded cursor operations and typed scalar/string reads |
| `jl::backend::ParcelWriter<Writer, Owner>` | Bounded cursor operations and typed scalar/string writes |
| `jl::backend::ParcelProvider<T>` | The owner's `Reader` and `Writer` associated types satisfy the corresponding contracts |

All required operations are `noexcept` and return the specified
`std::expected` result where failure is recoverable. An implementation with a
throwing operation, mismatched domain, or incompatible result type is rejected
by the corresponding concept. These checks validate signatures; an implementer
must also preserve the cursor, lifetime, and ownership semantics below.

## Selecting an implementation

Only the application's configuration includes concrete backend headers. For a
Parcel-only artifact, its configuration can be:

```cpp
#pragma once
#include <javaless/backend/ndk/parcel.hpp>

namespace example {
struct Provider {
    using State = void;
    using HardwareBuffer = void;
    using Parcel = jl::backend::ndk::Parcel;
};
}

namespace jl {
using DefaultBackend = example::Provider;
}
```

Select that header with `JAVALESS_BACKEND_CONFIG`. An explicit `void` component
means that this composition does not implement that facility. The Parcel
frontend additionally requires `ParcelProvider<T>`, so it cannot instantiate
against a composition without a complete Parcel component. Its reader and
writer types come from `T::Parcel::Reader` and `T::Parcel::Writer`; the provider
does not repeat those aliases.

## Using the frontend

```cpp
#include <javaless/os/parcel.hpp>

using Parcel = jl::os::Parcel<>;
using Error = jl::os::ParcelError<>;

std::expected<std::int32_t, Error> round_trip() noexcept {
    auto parcel = Parcel::obtain();
    if (!parcel) return std::unexpected(parcel.error());

    jl::ref borrowed{*parcel};
    if (auto result = borrowed->write_int(42); !result)
        return std::unexpected(result.error());
    if (auto result = borrowed->set_data_position(0); !result)
        return std::unexpected(result.error());
    return borrowed->read_int();
}
```

The public operations follow Java Parcel's ownership and shared mutable cursor
model, using C++ names and typed failures. This initial API covers cursor
position, object-free byte import, integer/boolean/floating-point values, and
nullable UTF-8 strings. The NDK implementation performs Android's wire encoding
and string conversion. It does not provide Binder-object or file-descriptor
serialization through the byte-import interface.

`ref<Parcel<T>>` borrows the owner. Copying a borrow does not create another
native parcel or retain ownership. The owner must outlive all operations through
the borrow. A const ownership view may change the underlying parcel's data and
cursor; callers must serialize access.

The NDK owner marks its native pointer with `using is_resource_type =
std::true_type`. The frontend needs no borrowing constructor or marker:
`ref` infers its representation through the private backend member. A resource
backend uses a non-owning facade; an ordinary backend uses an actual reference.
Both resource wrappers default-construct empty without acquiring a parcel.

## Cursor and error semantics

Each frontend operation obtains a fresh backend reader or writer view. A
backend reader snapshots the parcel's size when created; writes that change
that size invalidate that reader. Fresh views let the frontend support writing,
rewinding, and reading in sequence without retaining a stale read limit.

Seeking and skipping stay within the existing data. Rejected seek, bounds, and
allocation-limit operations preserve the original cursor. Native read failures
follow the backend's documented recovery behavior. Strings preserve the
difference between null and empty, and accept an explicit maximum byte count
to bound allocations. The default is one mebibyte, excluding the final NUL.

`jl::os::ParcelError<T>` and `jl::backend::ndk::ParcelError` are different types.
Their code classes provide named `constexpr` factories such as
`out_of_bounds()` and `invalid_data()`, with no public integer construction or
conversion. The mapping checks correspondence of every named code at compile
time before translating its private representation. Native status, cursor, and
static diagnostic text are preserved without allocating a diagnostic string.

## Build and verification boundaries

`//:sdk_parcel` provides the frontend headers; `//:parcel_contracts` provides
the neutral component contract. The Android NDK implementation is
`//:ndk_parcel`. The host-only `//:parcel_frontend_test` and
`//:ndk_parcel_test` use the genuine vendored AOSP Parcel behind an NDK-shaped
test adapter. That adapter and vendored Binder do not enter the post-exec APK
dependency graph.

Host tests cover ownership, typed errors, cursor operations, malformed input,
and encoding. They do not establish device Binder behavior or compatibility
with a particular manufacturer's private framework protocol.
