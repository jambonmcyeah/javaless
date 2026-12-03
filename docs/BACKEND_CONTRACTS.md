# Backend component contracts

The neutral contracts in `include/javaless/backend/` describe the operations
that a component must provide. They depend only on C++ and the shared value and
ownership types in `include/javaless/core/`. They contain no NDK, JNI, Android
version, or frontend implementation.

These contracts are additive prerequisites for the new component API. The
existing activity/context/window SDK remains unchanged in this change. Its
legacy `jl::Error`, `jl::Result`, and `jl::Status` aliases coexist with the new
domain-tagged values until their callers migrate.

## One provider composition

A provider names three component views. It has no instances, function table,
state object, or runtime selector:

```cpp
struct Provider {
    using Context = platform::Context;
    using HardwareBuffer = platform::HardwareBuffer;
    using Parcel = platform::Parcel;
};
static_assert(jl::backend::Backend<Provider>);
```

This is a composition excerpt: `platform` stands for implementations that
satisfy the contracts. Use `void` for an unavailable component. All three
aliases are mandatory, and every non-void component is checked against its full
contract. A Parcel-only provider therefore needs no window implementation,
while a provider that supplies an incompatible hardware buffer is rejected.

Each frontend requires both the aggregate contract and its own component, for
example `template<jl::backend::Backend T = jl::DefaultBackend>` with an
additional `jl::backend::ParcelProvider<T>` constraint. A successful aggregate
check does not mean that every optional component is present.

| Component concept | Associated types and required operations |
| --- | --- |
| `Window<T>` | Backend `Domain`; `extent()` and `redraw()` on a const view |
| `Context<T>` | Backend `Domain`; `Window` with the same domain; `window()`, `finish()`, `package_name()`, and `capabilities()` on a const view |
| `HardwareBuffer<T>` | Backend `Domain`, `Mapping`, and `Fence`; owned allocation, description, and owned RGBA mapping |
| `RgbaMapping<T>` | Matching-domain `Fence`; borrowed bytes, stride, and explicit unlock returning an owned fence |
| `SyncFence<T>` | Backend `Domain` and `has_fence()` |
| `Parcel<T>` | Backend `Domain`; creation and data-only import returning `owned<T>` |
| `ParcelReader<Reader, Parcel>` | Construction from a Parcel view; bounded cursor operations and typed scalar/string reads |
| `ParcelWriter<Writer, Parcel>` | Construction from a Parcel view; cursor operations and typed scalar/string writes |

`ContextProvider<T>`, `HardwareBufferProvider<T>`, and `ParcelProvider<T>` check
the corresponding provider alias. The Parcel provider check also validates its
associated `Reader` and `Writer`; checking the Parcel factories alone is not
enough. Window is derived from `T::Context::Window`, mapping and fence from
`T::HardwareBuffer`, and reader and writer from `T::Parcel`. A provider has no
redundant `State`, `Window`, `Mapping`, or `Fence` aliases.

Every operation in the contracts is `noexcept`. Recoverable operations return
the exact domain-specific `std::expected` type, including `owned<View>` when
ownership is acquired. A borrowed return cannot substitute for an owning
factory result.

## Views and lifetime

Resource and context/window components satisfy `jl::Reference`. Their copies
copy identity only; their default value is empty and their `release()` accepts
an empty value. `jl::owned<T>` holds a cleanup obligation separately from the
view. See [OWNERSHIP.md](OWNERSHIP.md) for adoption, optional owning-copy hooks,
and the lifetime rules that concepts cannot prove.

A const view can operate on its referenced resource. This is why `redraw()`
and `finish()` are const member operations. `Context::window()` returns another
borrowed view. The context, window, capability data, and package-name text must
remain valid for the duration promised by the implementation. None of these
contracts grants permission to clean up a borrowed resource.

## Distinct semantic domains

Backend values use an implementation-specific `Domain`. Frontend values use
`semantic::FrontendDomain<Provider>`. Their error codes, capabilities, extents,
buffer descriptions, usage flags, and Parcel errors are distinct C++ types.
Backend concepts reject frontend domains and mismatched associated domains.

Named code values have private representations and `constexpr noexcept`
factories. They cannot be default-created as an invalid code, constructed from
integers, or converted to integers through the public API. Explicit mapping
functions check correspondence between fixed semantic names before translating
representations. They preserve diagnostic data and native status information.
The general semantic error keeps its owned `message` string and `native_code`;
the Parcel error carries a cursor, native status, and static diagnostic text
accessible through `message()`.

## Selection and build targets

An artifact supplies one `JAVALESS_BACKEND_CONFIG` header that declares
`jl::DefaultBackend`. `backend/selected.hpp` is the only public header allowed
to include that configuration macro. It does not choose a concrete platform or
require a Context globally. Every translation unit in an executable or library
must use the same configuration; mixing default aliases is an ODR violation,
not a supported way to combine providers.

`//:core` exports neutral values and ownership. `//:backend_contracts` exports
the complete component contracts and selection header and depends only on
`//:core`. Implementations and frontends consume the contract target separately.
The architecture checker recognizes `backend/ndk/` as a concrete platform layer
and prevents portable code from reaching through that directory.

The contract test uses signature-only component fixtures. It checks partial
providers, absent aliases, invalid associated types, wrong domains, throwing
operations, and borrowed factory results without pretending to implement a
platform service. Its executable checks value/error mapping. These tests do
not establish Android device behavior or a complete SDL port.
