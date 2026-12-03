# Backend component contracts

The neutral contracts in `include/javaless/backend/` describe the operations
and public types supplied by a component. They depend only on C++ and the core
value/ownership types. They contain no concrete NDK, JNI, Android-version, or
frontend implementation. They are additive prerequisites: the existing SDK and
its legacy `jl::Error`, `jl::Result`, and `jl::Status` remain unchanged here.

## Select the components that exist

A provider is a type-level composition with aliases for the components it
supplies. It has no provider instance or runtime dispatch table:

```cpp
struct GraphicsProvider {
    using HardwareBuffer = platform::HardwareBuffer;
};
static_assert(jl::backend::Backend<GraphicsProvider>);
static_assert(jl::backend::HardwareBufferProvider<GraphicsProvider>);
```

This is a composition excerpt; `platform::HardwareBuffer` denotes a real
implementation satisfying that component contract. There are no placeholder
aliases for absent components. `Backend<P>` means that at least one of
`ContextProvider<P>`, `HardwareBufferProvider<P>`, or `ParcelProvider<P>` holds.
An empty provider is invalid.

Each frontend still requires the component it consumes, for example:

```cpp
template<jl::backend::HardwareBufferProvider T = jl::DefaultBackend>
class HardwareBuffer;

template<jl::backend::ParcelProvider T = jl::DefaultBackend>
class Parcel;
```

A valid Context therefore does not certify a provider's HardwareBuffer alias.
An unrelated missing or invalid alias does not disable a valid component; a
frontend trying to consume that invalid component is rejected by its own
constraint. This policy avoids coupling independent components.

The component concept belongs directly in the consuming template's parameter
list. Use a broader `Backend` constraint only for code that actually works with
any valid supplied component. Concept definitions themselves use unconstrained
parameters and express their requirements in their definition.

## Associated types are public exports

| Component | Public types and required operations |
| --- | --- |
| `Window<T>` | `Error`, `Extent`; const `extent()` and `redraw()` |
| `Context<T>` | `Error`, `Window`, `Capabilities`; const `window()`, `finish()`, `package_name()`, `capabilities()`; Context and Window share the same Error |
| `HardwareBuffer<T>` | `Error`, `Description`, `Usage`, `Mapping`, `Fence`; owned allocation, description and owned RGBA mapping |
| `RgbaMapping<T>` | `Error`, `Fence`; borrowed bytes, stride and unlock returning an owned fence; buffer/mapping Error and Fence must agree |
| `SyncFence<T>` | `has_fence()`; no error alias is needed for this infallible query |
| `Parcel<T>` | `Error`; creation and data-only import returning `owned<T>`, one shared cursor, and all scalar/string/array reads and writes |

Provider concepts check the whole consumed component, including Parcel's
complete read/write contract and HardwareBuffer's Mapping/Fence. Parcel readers
and writers are not independent associated types. Window is derived
from `Context::Window`. There is no provider State alias or repeated provider
Window/Mapping/Fence alias.

Error, format, usage, geometry and capability types are intentionally exported
by the backend component. Frontend fields and signatures use those exact types
from their canonical owning scope, without redundant public aliases, mirrored
factory classes, identity wrappers, domain markers or ordinal remapping. All
frontend categorical and error-code values come from the selected backend's
factory classes. Contextual frontend records may add operation information while
retaining the exact backend code; unknown backend values and failures remain
intact. Frontend validation uses backend status factories and remains separate
from thin native operations. A backend may keep private representation types
and convert those to its exports internally.
Structural concepts validate usable operations and associated types; they do
not prove that a class was declared in a particular namespace.

The concrete defaults under `semantic` are reusable values. `Error<CodeValue>` and
`HardwareBufferDescription<FormatValue, UsageValue>` parameterize the types
actually stored in their fields. These are functional storage parameters,
not tags. Description exports its Format/Usage; Usage exports its Flag; each
legacy error exports its Code. The general error retains `message` and `native_code`.
`semantic::ParcelError` stores `ParcelErrorCode` directly, without a nested
alias for that field's type. Parcel errors retain native status, cursor and static
diagnostic text; that text must outlive every copied error, and `message()`
returns a borrowed view.

## Factory-class code values

Exported error codes, capabilities, formats and usage flags are closed classes.
Named factories return the exact class by value and are `noexcept`. Equality,
copy/move operations and destruction are nonthrowing. Public default
construction, integer construction and integer casts are rejected. Flags are
combined through their usage/capability container rather than raw integers.

Our factories are `constexpr`, so callers can use them in constant expressions
or at runtime. The concept checks factory call shape without forcing constant
evaluation; compatible runtime factories remain usable for JNI and other
implementations. It cannot prove the declaration's `constexpr` spelling or all
semantics of a private representation. No public raw-value escape is supplied
by the default code classes.

## Views and lifetime

Resource and context/window components satisfy `jl::Reference`. Ordinary copies
copy identity only; default values are empty and `release()` accepts an empty
value. Factories that acquire ownership return `std::expected<owned<View>,
Error>`. A borrowed result cannot substitute for an owning factory. All contract
operations are `noexcept`.

A const view may operate on its referenced resource: `redraw()` and `finish()`
are const member operations. `Context::window()` returns another borrowed view.
The implementation documents how long that view and returned package-name text
remain valid. None of these contracts authorizes cleanup through a borrowed
view. See [OWNERSHIP.md](OWNERSHIP.md) for adoption and cleanup obligations.

## Configuration and build targets

An artifact supplies one `JAVALESS_BACKEND_CONFIG` header declaring
`jl::DefaultBackend`. Only `backend/selected.hpp` includes that configuration
macro. It chooses no platform on its own and requires no Context globally.
Every translation unit in an executable/library must use the same selection;
mixing default aliases is not a supported composition mechanism.

`//:core` exports generic values and ownership. `//:parcel_values` exports the
portable Parcel error and Bundle snapshot headers from `include/javaless/parcel/`
and depends only on core. `//:backend_contracts` exports the component/value
concepts and selection header and depends on these portable value targets.
Implementations and frontends consume the contracts separately; core does not
depend on Parcel or its frontend.

Component directories distinguish neutral `contracts.hpp` headers from concrete
implementation headers such as `backend/parcel/parcel.hpp`. The boundary checker
classifies concrete headers explicitly and prevents portable code from including
them directly. Sharing a directory does not allow a neutral contract to import
native APIs. The guard also rejects the obsolete `javaless/ndk/` and
`javaless/backend/ndk/` include paths.

The contract test uses signature-only component fixtures, rejects invalid
factory and associated-type combinations, and checks supplied-component
selection. Its bounded executable exercises real value storage and factories
selected at runtime. These checks do not establish Android device behavior or
a completed SDL port.

## Hardware-buffer headers

`include/javaless/backend/hardware_buffer/contracts.hpp` contains the neutral
HardwareBuffer, mapping, fence, format and usage concepts.
`include/javaless/backend/hardware_buffer/hardware_buffer.hpp` contains the
concrete native implementation. They share the component directory while
retaining separate Bazel dependencies and portable/native include boundaries.
The frontend value header remains `include/javaless/graphics/hardware_buffer_types.hpp`.
