# Backend component contracts

The neutral contracts in `include/backend/contracts/` describe the operations
and public types supplied by a component. They depend only on C++ and neutral
core values/ownership, with no concrete NDK, JNI, Android-version, or SDK
implementation dependency. They use `backend::contracts::<subsystem>`;
[DIRECTORY_LAYOUT.md](DIRECTORY_LAYOUT.md) defines the full mapping. The legacy
`core::Error`, `core::Result`, and `core::Status` retain their existing behavior.

## Select the components that exist

A provider is a type-level composition with aliases for the components it
supplies. It has no provider instance or runtime dispatch table:

```cpp
#include <backend/contracts/backend.hpp>
#include <backend/ndk/hardware/hardware_buffer.hpp>

struct HardwareProvider {
    using HardwareBuffer = backend::ndk::hardware::HardwareBuffer;
};
static_assert(backend::contracts::Backend<HardwareProvider>);
static_assert(backend::contracts::hardware::HardwareBufferProvider<HardwareProvider>);
```

The named `backend::ndk::NdkBackend` supplies HardwareBuffer, Audio, and Parcel.
`backend::android17::Android17Backend` adds the Bundle value and Android17 codec
association while reusing those stable native components. Their headers are
`backend/ndk/ndk.h` and `backend/android17/android17.h`. A smaller composition such
as the example is also valid; absent components need no placeholder aliases.

`backend::contracts::Backend<P>` means at least one of the following holds:

- `content::ContextProvider<P>`
- `hardware::HardwareBufferProvider<P>`
- `os::ParcelProvider<P>`
- `media::Audio::Provider<P>`

Those names are relative to `backend::contracts`. An empty provider is invalid;
an Audio-only provider is valid. The existing Android17 runtime and test-only
JNI adapter use legacy virtual Context/Window interfaces, so neither named
composition declares a typed Context component and there is no production
`JniBackend`.

Each frontend still requires the component it consumes, for example:

```cpp
template<backend::contracts::hardware::HardwareBufferProvider T = backend::DefaultBackend>
class HardwareBuffer;

template<backend::contracts::os::ParcelProvider T = backend::DefaultBackend>
class Parcel;
```

A valid Context therefore does not certify a provider's HardwareBuffer alias.
An unrelated missing or invalid alias does not disable a valid component; a
frontend trying to consume that invalid component is rejected by its own
constraint. This avoids coupling independent components.

Name the actual component concept directly in the consuming template parameter
list. Use the aggregate `Backend` only when an implementation works with any
supplied component. C++ requires a concept definition's own parameters to remain
unconstrained; express its prerequisite concepts after `=`.

## Associated types are public exports

Contract names in this table are relative to `backend::contracts`.

| Component | Public types and required operations |
| --- | --- |
| `view::Window<T>` | `Error`, `Extent`; const `extent()` and `redraw()` |
| `content::Context<T>` | `Error`, `Window`, `Capabilities`; const `window()`, `finish()`, `package_name()`, `capabilities()`; Context and Window share the same Error |
| `hardware::HardwareBuffer<T>` | `Error`, `Description`, `Usage`, `Mapping`, `Fence`; owned allocation, description and owned RGBA mapping |
| `hardware::RgbaMapping<T>` | `Error`, `Fence`; borrowed bytes, stride and unlock returning an owned fence; buffer/mapping Error and Fence must agree |
| `hardware::SyncFence<T>` | `has_fence()`; no error alias is needed for this infallible query |
| `os::Parcel<T>` | `Error`; creation and data-only import returning `owned<T>`, one shared cursor, and all scalar/string/array reads and writes |
| `media::Audio::Component<T>` | Closed categorical/status factories, `Stream`, `StreamBuilder`, and their native operation shapes; see [AUDIO.md](AUDIO.md) |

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

HardwareBuffer's error payload must support nonthrowing construction from its
stored code type, an owned `std::string`, and an integer native status. Its
frontend uses the backend's code factory for configuration errors and sets the
native status to zero because no platform call took place. Moving an already
created diagnostic into the error must not throw; unexpected allocation failure
while creating diagnostic text still follows the documented fatal dependency
exception policy.

The concrete defaults under `core::semantic` are reusable values. `Error<CodeValue>` and
`HardwareBufferDescription<FormatValue, UsageValue>` parameterize the types
actually stored in their fields. These are functional storage parameters,
not tags. Description contracts inspect their stored `format` and `usage`
types directly; descriptions do not repeat those types as aliases. Usage exports
its Flag. Error
contracts validate the type of the stored `code` field directly, so a payload
does not need a redundant `Code` alias. The general error retains `message` and
`native_code`. Default-initialized extents have zero width and height, making
the empty value safe to inspect.
`core::semantic::ParcelError` stores `ParcelErrorCode` directly, without a nested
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

Resource and context/window components satisfy `core::Reference`. Ordinary copies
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
`backend::DefaultBackend`. Only `backend/selected.hpp` includes that configuration
macro. It chooses no platform on its own and requires no Context globally.
Every translation unit in an executable/library must use the same selection;
mixing default aliases is not a supported composition mechanism.

`//:core` exports generic values and ownership. `//:parcel_values` exports
`core/parcel_semantics.hpp` and `core/bundle_data.hpp` and depends only on core.
`//:backend_value_contracts` owns the shared code/error constraints;
`//:audio_contracts` depends on that portable leaf and core.
`//:backend_contracts` owns the aggregate and other subsystem contracts and
consumes both leaves, so Audio participates in aggregate validity without a
cyclic target dependency or mandatory native Audio linkage. Implementations and
frontends consume these contracts separately; core has no SDK dependency.

Concrete headers under `include/backend/ndk/` and
`include/backend/android17/` remain outside the portable contract targets. The
selected configuration is the only frontend include boundary for them. The old
shared component folders and legacy public paths have no forwarding headers or
migration exemptions. The canonical directory rule permits named backend roots;
it does not permit native imports from `include/backend/contracts/` or the SDK.

The contract test uses signature-only component fixtures, rejects invalid
factory and associated-type combinations, and checks supplied-component
selection. Its bounded executable exercises real value storage and factories
selected at runtime. These checks do not establish Android device behavior or
a completed SDL port.
