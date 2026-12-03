# Frontend and backend contract

The SDK has two logical layers: a portable **frontend** and concrete
**backends**. Explicit integration code composes them with an application and
performs the conversions at that boundary. Integration is an application
composition responsibility, not a third interchangeable SDK backend.

The C++ namespace is `jl`. The project and include prefix remain `javaless`:
for example, `<javaless/content/context.hpp>` defines `jl::content::Context`.

## Source boundaries

| Location | Responsibility | Allowed project dependencies |
| --- | --- | --- |
| `include/javaless/{app,content,graphics,os,view}/` and portable implementation under `src/sdk/` or `src/frontends/` | Frontend templates, application policy, lifecycle sequencing, public values | Other frontend headers, neutral core, generic backend contracts and the selection seam |
| `include/javaless/core/`, excluding `error.hpp` | Neutral `ref`, `Result`, domain-tagged semantic definitions and compile requirements | Neutral core and the C++ standard library |
| `include/javaless/core/error.hpp` | Frontend `Error<T>`, `ErrorCode<T>` and `Status<T>` | Neutral semantic definitions and selected provider |
| `include/javaless/backend/*.hpp` | Provider concepts and the single selection seam | Neutral core and generic contracts; only `selected.hpp` includes the configured composition header |
| `include/javaless/backend/ndk/`, `src/platform/ndk/` | Version-independent NDK resource and Parcel adapters | Neutral types, generic contracts and actual NDK APIs |
| `include/javaless/backend/jni/`, `src/platform/jni/` | Version-independent JNI state and provider | Neutral types, generic contracts and actual JNI APIs |
| `include/javaless/backend/android17/`, `src/platform/android17/` | Android 17 provider, private framework protocol, discovery and platform mechanics | Neutral contracts, shared backend components and this version's private implementation |
| `include/javaless/integration/`, `src/integration/android17/` | Context construction, application entry, lifecycle/input adaptation and mapped-frame handoff | The frontend and the selected backend, with explicit domain conversions |

NDK and JNI code are backend implementations. Neither depends on a particular
Android-version backend. Android 17 composes the shared NDK component with its
private framework adaptation. A future version implements the same contracts;
it does not add version branches throughout the frontend.

Private window/graphics code uses backend-domain extents and frame descriptors.
The Android integration invokes the application's draw callback with a borrowed
`std::span<std::byte>`, a frontend `Extent<>` value and the actual row stride in
bytes. The current software-window path supplies RGBA8888 pixels. The mapping
remains valid until the callback returns; the application must not retain the
span. The SDK has no Canvas, rectangle-fill routine or other software renderer.
The demo's pixel drawing is local to `examples/demo/main.cpp`. The backend does
not expose a frontend activity session or frontend error through its interface.
Bootstrap and post-exec linkage restrictions remain separate requirements in [ARCHITECTURE.md](ARCHITECTURE.md).

## One provider composition per artifact

Every public frontend type uses the same constrained provider parameter,
`template<backend::Backend T = DefaultBackend>`. The artifact selects one C++ configuration header. That header
includes the concrete provider and defines one alias, for example:

```cpp
#include <javaless/backend/android17/backend.hpp>

namespace jl {
using DefaultBackend = backend::android17::Provider;
}
```

The build supplies that header through `JAVALESS_BACKEND_CONFIG`. The generic
[selection header](../include/javaless/backend/selected.hpp) is the only place
with an injected include; it only includes the configuration and imposes no
context requirement on a resource-only provider. Frontend template constraints
validate the chosen composition. The Android 17 and JNI configuration headers live beside
their respective providers. Tests can supply their own explicit configuration.

The build must propagate one configuration consistently to every frontend,
integration, backend and application translation unit in an executable or
library. This is not a local alias to change midway through an artifact, and it
is not runtime backend discovery. Including conflicting configuration aliases
is ill-formed; consistent compilation and dependencies are still a build-graph
responsibility. The lexical boundary checker cannot prove cross-translation-unit
configuration equality.

`Context<T>`, `Window<T>`, `Activity<T>`, `ActivitySession<T>` and `Extent<T>`
all take the **provider composition** as `T`. There is no provider object
stored by a frontend facade. The composition declares `State`, `HardwareBuffer`
and `Parcel`; `void` explicitly means a component is unsupported. Mapping and
fence types come from `T::HardwareBuffer::Mapping` and
`T::HardwareBuffer::Fence`. Parcel reader/writer types come from
`T::Parcel::Reader` and `T::Parcel::Writer`.
Public frontend resource facades are a separate follow-up; they will use
this same composition parameter rather than redefine its meaning.

Defaults remove repeated provider names, but C++ type positions still normally
need `<>`:

```cpp
class MyActivity final : public jl::app::Activity<> {
public:
    jl::Status<> on_create(jl::ref<jl::content::Context<>> context) noexcept override {
        return context->window()->redraw();
    }
};
```

Class template argument deduction is available where the declaration and
arguments support it, such as an `Extent` value initialized from its dimensions.
It does not make a class-template name an ordinary type in a base class,
`ref` argument or nested static-member expression. Use `Activity<>`,
`ref<Context<>>`, and `ErrorCode<>::invalid_argument()` in those positions, or
create a local application alias for the complete type.

## Consumed provider concepts

The aggregate `backend::Backend<T>` in
[backend/backend.hpp](../include/javaless/backend/backend.hpp) checks every
non-void component. Context/window operations are checked when `State` is
provided; a hardware owner is checked through `HardwareBufferProvider<T>`;
a Parcel owner and both cursor adapters are checked through `ParcelProvider<T>`.
An invalid provided component cannot pass because a different component happens
to work. Each frontend additionally requires the specific component it consumes.
A provider with `State = void` needs no context methods, and cannot instantiate
`Context<T>` or `Window<T>`.

The component concepts have names such as `backend::Context`,
`backend::HardwareBuffer`, and `backend::Parcel`. Concrete implementations live
in separate namespaces: for example, `backend::ndk::HardwareBuffer` and
`backend::android17::Provider`. The declarations in
[backend/contracts.hpp](../include/javaless/backend/contracts.hpp) constrain the
context and window frontends themselves. Similarly named methods alone do not
satisfy a contract with different types or exception specifications.

For a provider `P`, let `State = P::State` and `D = P::Domain`. `D` must not be a
frontend domain. The actual context/window requirements are:

| Static provider operation | Arguments | Exact result |
| --- | --- | --- |
| `P::extent` | `ref<const State>` | `semantic::Extent<D>` |
| `P::redraw` | `ref<State>` | `semantic::Status<D>` |
| `P::finish` | `ref<State>` | `semantic::Status<D>` |
| `P::package_name` | `ref<const State>` | `std::string_view` |
| `P::capabilities` | `ref<const State>` | `semantic::Capabilities<D>` |

Every operation must be `noexcept`. `backend::Window<P>` checks the window subset;
`backend::Context<P>` includes the remaining context operations. The exact result
checks reject an accidentally returned frontend `Status<P>` or extent even when
its fields happen to look the same. State may be incomplete where a declaration
alone is sufficient; the concept does not require an unnecessary provider
instance, state allocation or default constructor.

The aggregate checks the Android composition's resource requirements through
[HardwareBufferProvider](../include/javaless/backend/hardware_buffer_types.hpp).
They verify the associated owner, mapping and fence types, their compatible
domains, move/destruction requirements, and the actual allocation, description,
locking and unlocking signatures. The JNI composition declares both resource
components `void`: it satisfies the aggregate and its context contract, while
hardware and Parcel frontends remain unavailable. Unsupported operations do not
gain a success-returning implementation merely to satisfy a concept.

Negative compile-time checks in the SDK tests cover missing methods, incorrect
results, frontend domains in a backend contract, potentially throwing operations,
missing composition aliases and malformed non-void components. A Parcel owner
without its cursor adapters is rejected even when the owner contract alone
passes. Runtime tests exercise the real frontend forwarding as well as the
concept declarations.

## Different domain types, one semantic definition

Frontend and backend values are different types. The frontend domain is
`semantic::FrontendDomain<T>`. Each backend component uses its own domain tag;
for example, the Android 17 context and its shared NDK hardware component need
not share a backend domain. Neutral factories generate the corresponding types
from the same semantic definition.

This applies to errors, extents, capabilities and hardware descriptions,
formats and usage flags. `Error<T>` contains a frontend code, a diagnostic string
and an optional native status number. A backend's error contains its own code
type. A native OS status remains diagnostic data, not an SDK error-code identity.

Code values are closed classes with private representations and named
`static constexpr` `noexcept` factories:

```cpp
auto code = jl::ErrorCode<>::invalid_argument();
if (code == jl::ErrorCode<>::permission_denied()) {
    // Handle the semantic category.
}
```

There is no public raw integer constructor, implicit integer conversion or
invalid default code. Private ordinal enums use implicit values; the SDK does
not promise fixed numeric error identifiers. Factories and mappings can run in
constant evaluation where their inputs permit it. Runtime JNI results can still
select a code or require a small runtime conversion.

The neutral mapping helpers check named semantic correspondence with `consteval`
proofs before using an equivalent representation conversion. They do not assume
that two equal-sized lists have the same meanings. Mapping errors moves the
existing diagnostic payload rather than allocating a replacement string.
Capability sets cross the boundary by value; a frontend reference never aliases
a backend-domain object. Hardware descriptions map their fields and verified
semantic codes explicitly. Native NDK constants use the necessary small native
converter because their representation is not the SDK's private representation.

There are no reinterpret casts between unrelated frontend/backend objects and
no public frontend `backend()` escape hatch. Neutral vocabulary types such as
`ref<T>` and `Result<Value, ErrorType>` remain neutral instead of gaining an
unrelated provider argument.

## Borrowing and construction

`Context<T>` embeds `Window<T>`, which holds the one borrowed state reference.
Both are pointer-sized in the current implementations. They have no backend
vtable. Copy or move construction preserves the existing state binding;
assignment is deleted so the write-through semantics of an ordinary `ref`
cannot accidentally copy a complete backend state.

Backend state must outlive every context/window facade. A reference returned by
`context.window()` must also not outlive that particular context facade.
Borrowing a window from an rvalue context is rejected. The state-taking
constructors are private. Integration creates the facade through
[integration::ContextAccess](../include/javaless/integration/context.hpp), and
applications obtain it through `Activity<T>::on_create`.

An ordinary `ref<T>` stores an actual `T&`. It is non-null, rejects temporary
objects, does not extend lifetime, and uses `ref<const T>` for a const borrow.
Copying the reference preserves the binding. Assigning an ordinary reference
writes through to the existing object; it does not rebind it.

Eligible native resource owners use the explicit `ResourceReferenceOwner`
contract. Their `ref` specialization contains a genuine borrowed owner facade
in union storage. Its private construction copies only the native identity:
no ownership transfer, allocation, retain or release. The union does not run
the owner's cleanup when the borrow ends. Such a borrow exposes const owner
access and has no assignment operation that could accidentally take ownership.

An eligible nested owner contains its backend owner by value. Its private
borrowed constructor initializes the nested backend borrowed facade directly.
The narrow frontend forward declarations and friendship in the native hardware
owner header support this construction; they do not introduce frontend values
into backend public signatures. Owners and borrows carry the required direct
`[[clang::trivial_abi]]` annotations. Size, alignment, standard-layout and relevant
Clang traits are checked, and representative calling conventions are tested.
These mechanical checks do not prove the intent of an owner’s private borrowed
constructor; that remains an ownership review obligation.

## Static calls and inlining limits

Frontend forwarding and small mappings are header-defined and use
`[[clang::always_inline]]` directly where appropriate. The project assumes
Clang; there is no compiler-portability attribute macro. The annotation does
not provide a missing implementation or erase a real platform operation.

The Android and JNI providers expose small cached-state getters in their
headers. Their frontend wrapper and getter can inline together. Heavy Binder
or JNI operations remain direct out-of-line leaves; further body inlining
across translation units requires LTO. The frontend adds no runtime backend
lookup, function table or virtual backend call.

Application callbacks remain virtual application policy. `Activity<T>` and
`ActivitySession<T>` encode the provider in their types, so a callback cannot
silently acquire the context type from a different provider. Lifecycle
sequencing is a template definition rather than a precompiled object whose
default backend could differ from the application’s selection. Draw dispatch
forwards the pixel span, extent and stride; rendering algorithms belong to the
application or to an actual platform drawing API adapter.

## Architecture checks and evidence limits

[tools/check_sdk_boundaries.py](../tools/check_sdk_boundaries.py) remains a small
include/name guard. It checks the two layers, neutral core/contracts, concrete
components, selection seam and explicit integration. The injected configuration
include is permitted only in `backend/selected.hpp`. Relative includes and
resolved symlinks do not bypass the same dependency rules. The only frontend
name exception in a backend is the narrowly recognized native-owner forward
declaration/friendship described above; an actual frontend-valued API is still
rejected.

The guard does not replace C++ concepts, compiler type checking, build-graph
selection, ABI inspection or ownership review. It does not parse every possible
C++ spelling or prove the absence of all indirect dependencies. Platform,
generated and vendored header availability is checked by their declared build
inputs and compiler toolchains. Locked upstream source snapshots are evidence,
not project frontend/backend implementation. It does not replace the separate
post-exec link audit.

Synthetic boundary regression tests cover both allowed composition and rejected
crossings. Host SDK/JVM/resource tests and Clang/NDK ABI probes exercise the
implementation. These checks do not establish device compatibility or a full
SDL3 port; the outstanding functionality is tracked in
[SDL3_PORT.md](SDL3_PORT.md).
