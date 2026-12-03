# Proposal: middleend services and a stable SDK frontend

**Status: design for review. This PR changes documentation only.** Implementation
of this architecture is paused until the design is accepted. Existing work is
preserved on separate branches; its placement under the previous two-layer
model is not evidence that it already satisfies this proposal.

## 1. Decision in brief

Introduce a middleend for reusable configuration, orchestration, validation,
and stateful services. Keep the SDK frontend as a small, stable public surface.
Backend code can use middleend services to implement higher-level Android
operations without depending on the SDK.

The rule is about **which contract a consumer uses**, not how many wrapper
objects or function calls exist:

- The frontend consumes explicitly defined middleend contracts.
- Middleend and backend implementations can call each other through declared
  contracts. Neither depends on frontend implementation.
- A selected middleend service can be the exact backend type when its contract
  and behavior are already sufficient. Its contract can explicitly reuse the
  backend contract.
- Composition is selective. A native Audio stream can coexist with a real
  middleend configuration service, a generic Parcel service, and an Android17
  protocol adapter in the same artifact.
- Templates, concepts, and ordinary type selection provide this composition.
  No service locator, mandatory inheritance hierarchy, virtual backend,
  function-table registry, or empty forwarding middleend class is introduced.

```mermaid
flowchart TD
    App["Application"] --> Front["SDK frontend"]
    Front --> Mid["Selected middleend contracts"]
    Mid <--> Back["Backend capabilities and adapters"]
    Back --> Native["Platform and compiler facilities"]
    Mid --> Contracts["Portable contract declarations"]
    Back --> Contracts
```

An implementation selected behind a middleend contract may be a backend type.
That permitted pass-through does not require an extra node in the machine-code
call path. The frontend must not bypass selection by naming a concrete backend
or using operations absent from the middleend contract.

## 2. Why the existing split needs to change

The current policy assigns configuration and orchestration to the frontend.
That makes useful behavior unavailable to a backend that needs to build another
operation from it. An Android17 Binder adapter needs checked Parcel operations,
for example, but should not have to import `sdk::os::Parcel` to obtain them.

The existing Parcel implementation also mixes native operations with limits,
bounded-reader state, allocation, array preflight, and array-write composition.
The nominal common array source still implements concrete NDK classes. Moving
all of that code into another backend directory would preserve the underlying
responsibility problem. See the current [Parcel declarations](../include/backend/ndk/os/parcel.hpp),
[NDK array implementation](../src/backend/ndk/os/parcel_arrays.cpp), and
[common array source](../src/backend/common/os/parcel_arrays.cpp).

Audio illustrates why the new design must support both real middleend logic and
pass-through. Its [backend contract](../include/backend/contracts/media/audio.hpp)
already describes useful native streams, builders, exact statuses, and closed
factory classes. Its [current SDK implementation](../include/sdk/media/audio.hpp)
also owns defaults, validation before setters, buffer and timeout checks,
property aggregation, and operation context. The native-shaped parts can pass
through; those policies must move out of the SDK.

The same issue appears in lifecycle, input, drawing, and generated codec calls.
The proposal addresses actual consumers and ownership, not just directories.

## 3. Responsibilities

| Role | Owns | Does not own |
| --- | --- | --- |
| SDK frontend | Public class and operation surface; explicit conversion between SDK views and selected middleend views; public C include facade | Configuration policy, parsing algorithms, allocation decisions, lifecycle state machines, native calls |
| Middleend | Configuration and defaults; validation policy; checked parsing and collection algorithms; operation composition; state machines; call budgets; contextual diagnostics | Concrete native handles in its portable API; SDK objects; private Android layouts invented without a backend profile |
| Native backend leaf | Native calls and callback adaptation; native resource acquisition/release; transport mechanics; exact native statuses and required native-result handling | User configuration defaults, application policy, arbitrary allocation budgets, SDK convenience APIs |
| Versioned backend adapter | Android-version-specific identities, private protocol knowledge, discovery, and adaptation; uses injected middleend services where needed | Shared policy copied into each version; SDK classes; independent selection of a whole runtime |
| Common backend support | Reusable backend mechanisms that remain backend responsibilities | A holding area for portable configuration or orchestration |
| Contracts and value declarations | Explicit associated types, operations, results, lifetime rules, and shared boundary data | Selected implementations, native initialization, runtime dispatch |
| Composition | Bind concrete capabilities and services for one artifact; instantiate native ABI glue | Operation policy, repeated validation, business logic |
| Application glue | Adapt declared callbacks to the application's SDK-facing interface; executable startup; demo rendering | Lifecycle decisions or native protocol implementation |
| Core | Domain-neutral ownership and utilities, including `core::owned<T>` | Parcel errors, Android lifecycle vocabulary, subsystem configuration |

“Common” describes reuse across versions. “Backend” and “middleend” describe
responsibility. “Bootstrap” and “runtime” describe the execution phase. These are
separate dimensions; none can substitute for the others.

## 4. Two explicit seams, with pass-through as a normal choice

Backend contracts describe capabilities consumed by middleend services.
Middleend contracts describe services consumed by the SDK or a backend adapter.
Each consuming template names the actual concept it needs.

A service with no additional behavior can reuse an existing contract:

```cpp
namespace middleend::contracts::media::Audio {

template<class T>
concept Component = backend::contracts::media::Audio::Component<T>;

} // namespace middleend::contracts::media::Audio
```

This is an explicit middleend contract. It does not copy the backend's
requirements or invent new associated types. Concept definitions keep
unconstrained parameter syntax, with prerequisite concepts in their expression;
actual consumers use constrained template parameters.

For example, a composition may select:

```cpp
struct NativeAudioServices final {
    using Audio = backend::ndk::media::Audio;
};

static_assert(middleend::contracts::media::Audio::Component<
    NativeAudioServices::Audio>);
```

That alias selects an implementation; it does not create a second Audio type.
There is no requirement for a `middleend::media::Audio` class whose only purpose
is to forward the same operations.

Selection can be narrower than a complete family. A configuration coordinator
can be a real middleend type while its resulting stream is the exact native
stream type. Surface submission can pass through while frame preparation is a
separate middleend service. The declared service contracts must state the exact
types connecting these pieces.

Pass-through is valid only when the selected behavior meets the middleend
contract. It does not justify leaving Audio configuration, checked buffer
handling, or timeout conversion in the SDK. If those are part of the public
operation, the selected service must implement them below the frontend.

### Contract requirements

Every type, field, factory, and operation used by a consumer must be specified
by its seam. Contracts state `noexcept` and exact `std::expected` results,
including associated error and resource types. They also document semantic
requirements that a concept cannot prove, such as whether an ownership-taking
factory consumes its input on failure.

Use named associated types such as `Configuration`, `Error`, `Binder`, and
`FileDescriptor` when a consumer needs them. `decltype` may express a
relationship between specified operations or fields; it must not discover an
unstated implementation vocabulary. A disconnected `static_assert` fixture is
not enough: the production consumer itself must use the concept.

No whole-system contract requires every service to exist. A Parcel-only
composition remains valid for Parcel consumers, and an unrelated missing Audio
or Activity service must not disable it.

## 5. Proposed paths and selection

The existing subsystem grouping and `PascalCase`/`snake_case` conventions remain.

| Path | Namespace or role |
| --- | --- |
| `include/core/` | Domain-neutral `core` utilities |
| `include/backend/contracts/<subsystem>/` | `backend::contracts::<subsystem>` capability concepts |
| `include/middleend/contracts/<subsystem>/` | `middleend::contracts::<subsystem>` service concepts and dependency-only boundary contracts |
| `include/backend/ndk/<subsystem>/`, `src/backend/ndk/<subsystem>/` | Stable native backend leaves |
| `include/backend/common/<subsystem>/`, `src/backend/common/<subsystem>/` | Generic backend mechanisms, where any are needed |
| `include/backend/android17/<subsystem>/`, `src/backend/android17/<subsystem>/` | Android17 adapters, profiles, discovery, and private protocol knowledge |
| `include/middleend/<subsystem>/`, `src/middleend/<subsystem>/` | Shared service implementations and canonical subsystem values |
| `include/sdk/<subsystem>/`, `src/sdk/<subsystem>/` | Stable SDK facade |
| `include/composition/runtime/`, `src/composition/runtime/` | Runtime service wiring and selected ABI instantiation |
| `include/composition/bootstrap/`, `src/composition/bootstrap/` | Separate compiler/bootstrap wiring |
| `src/app/` | Application startup and SDK callback adapters |

Portable value-only headers can live beside their middleend subsystem, for
example `middleend/app/activity_values.hpp`. They contain no selected service or
implementation dependency. Contracts and producers may include these canonical
definitions without importing a state machine.

`composition/selected.hpp` is the single selection entry point used by SDK
facades and explicitly designated artifact-binding translation units. A
configuration selects services, not runtime provider instances. Generic
middleend implementations and backend adapters do not include this header.

The existing artifact configuration mechanism can be migrated at that one
boundary. It must not become a macro read independently by every backend. Every
translation unit contributing to an artifact uses the same selection, including
its codec ABI implementation.

### An acyclic example composition

The following names illustrate proposed interfaces; they are not declarations
that this PR adds to the repository:

```cpp
struct Android17Runtime final {
    using Parcel = middleend::os::Parcel<backend::ndk::os::Parcel>;
    using Binder = middleend::os::Binder<backend::ndk::os::Binder, Parcel>;
    using Framework = backend::android17::app::Framework<Binder, Parcel>;
    using Activity = middleend::app::Activity<Framework>;

    // An exact native implementation can fill a declared middleend role.
    using Audio = backend::ndk::media::Audio;
};
```

This is ordinary type composition. Each service can instead be supplied by a
different implementation satisfying the same declared contract. An Audio policy
coordinator can be added without replacing unrelated services.
Preserving the existing public Audio configuration and checked transfer
operations requires selecting those policy services in the production
composition; the abbreviated native-only selection does not provide them.

## 6. Bidirectional calls without cyclic dependencies

Allowing backend and middleend calls in both directions does not permit cyclic
headers, Bazel targets, concepts, type aliases, or error definitions.

Separate a native leaf from the higher adapter that uses it. In the example
above, middleend Parcel calls the native Parcel leaf; the Android17 Framework
adapter uses the already-defined Parcel/Binder services. It never requests the
entire `Android17Runtime` from inside its own definition.

The build order is:

1. Neutral values and dependency-only contracts.
2. Native leaf declarations/implementations and generic service definitions.
3. Higher adapters parameterized by the small service contracts they consume.
4. A composition target that instantiates the selected combinations.
5. SDK facades and the application's outer adapters.

A backend template can include a middleend contract without including the
concrete middleend implementation. Its required definitions are present when
the composition instantiates it. Non-template native work can remain in `.cpp`
leaves. Shared non-template middleend helpers remain separate libraries.

For a reverse call within an operation, inject a narrower read session or
receiver. A Bundle decoder consumes a Parcel read-session contract containing
scalar/string/array/cursor operations; that contract does not contain
`read_bundle` or the enclosing Bundle service. This avoids a recursive
`Parcel<Bundle<Parcel<...>>>` definition.

Errors follow the same ordering. Native errors cannot depend on an injected
middleend receiver's error. A protocol adapter can preserve a lower Parcel
service error, but an Activity error must not contain a Framework error that
in turn contains that same Activity error.

Runtime callbacks can also reverse direction through an explicit receiver
contract. Native C callback/userdata pairs remain permissible where the native
ABI requires them; they are not a runtime backend-selection mechanism.

## 7. Example: a thin Parcel facade

This reduced example shows the proposed seam and ownership transfer. It omits
unrelated Parcel operations and normal includes. A complete contract must list
all operations consumed by the real facade and its backend users.

```cpp
namespace middleend::contracts::os {

template<class P>
concept Parcel = core::Reference<P> && requires(
    const P& parcel,
    std::optional<std::span<const std::int32_t>> values,
    const typename P::Configuration& configuration) {
    typename P::Configuration;
    typename P::Error;
    requires std::is_nothrow_move_constructible_v<typename P::Error>;
    requires std::is_nothrow_destructible_v<typename P::Error>;
    { typename P::Configuration{} } noexcept
        -> std::same_as<typename P::Configuration>;
    { P::obtain() } noexcept
        -> std::same_as<std::expected<core::owned<P>, typename P::Error>>;
    { parcel.write_i32_array(values, configuration) } noexcept
        -> std::same_as<std::expected<void, typename P::Error>>;
};

} // namespace middleend::contracts::os

namespace sdk::os {

template<middleend::contracts::os::Parcel Service>
class [[clang::trivial_abi]] Parcel final {
public:
    constexpr Parcel() noexcept = default;

    explicit constexpr Parcel(Service view) noexcept : value_(view) {}

    [[nodiscard]] static std::expected<core::owned<Parcel>, typename Service::Error>
    obtain() noexcept {
        auto acquired = Service::obtain();
        if (!acquired) return std::unexpected(std::move(acquired.error()));
        return core::owned<Parcel>::adopt(Parcel{acquired->detach()});
    }

    [[nodiscard, clang::always_inline]]
    std::expected<void, typename Service::Error> write_i32_array(
        std::optional<std::span<const std::int32_t>> values,
        const typename Service::Configuration& configuration = {}) const noexcept {
        return value_.write_i32_array(values, configuration);
    }

    [[clang::always_inline]] void release() noexcept { value_.release(); }

private:
    Service value_;
};

} // namespace sdk::os
```

The production default template argument comes from the artifact's selected
Parcel service. Explicit template selection remains available. The frontend
does not choose limits, allocate a result collection, inspect a native pointer,
or construct a validation error. Default initialization above uses the
middleend's configuration definition rather than repeating its values.

The explicit view constructor accepts exactly the selected service view. It
copies identity only and is useful at the application callback boundary. It
does not acquire, adopt, validate, or discover ownership. It accepts no raw
native pointer and needs no `ref`, reflection, `ContextAccess`, or per-frontend
borrowing framework. An owning factory detaches/adopts exactly once, as shown.

Where a service declares owning-copy support, its facade also forwards the
corresponding `copy` and/or `copy_assign` hooks required by `core::owned`.
Ordinary view copies remain shallow. These hooks are optional capabilities;
the reduced Parcel example neither needs nor invents them.

For simple middleend selections, `Service` can be the exact backend type. For
Parcel it is a real service because the required policy is substantial.

## 8. Parcel, arrays, Binder, and Codec

### Native Parcel

The native leaf owns the native Parcel and exposes the operations required by
its declared capability contract:

- Native cursor/size access and native position changes.
- Direct scalar, string, and bulk-array operations.
- Native UTF conversion and the adaptation required by native C callbacks.
- Binder, file-descriptor, and status-header operations with explicit resource
  ownership and exact native diagnostics.
- Native import/unmarshal primitives, without deciding the complete import
  factory sequence.

It owns no configurable string/array maximum, default policy, bounded read
session, application allocation strategy, or convenience write algorithm.
Efficient bulk native copies remain available; moving project logic must not
turn every array into a series of unnecessary native scalar calls.

### Middleend Parcel

The reusable Parcel service owns configuration/defaults, checked read sessions,
wire preflight, bounds and alignment validation, null/empty distinctions,
collection allocation, and orchestration. It coordinates operations such as
create, import, check extent, and rewind.

**All project array-writing algorithms move to shared middleend code**, proposed
as `middleend/os/parcel_arrays.*`, parameterized by declared capabilities. Under
the new architecture this is the common implementation the earlier review
requested, rather than another concrete NDK implementation in a `common` file.
Array validation happens before the first mutation where it can be preflighted.
A later native failure still may leave partial output; no rollback is promised
unless an explicit transactional operation actually provides it.

Ordinary Parcel configuration should be operation-local or belong to an
explicit read/decode session. A one-pointer Parcel view must not silently gain
a heap allocation merely to remember default limits.

A native allocation callback receives a narrowly specified middleend-owned
receiver. Its lifetime, synchronous/retained behavior, output storage, and
nonthrowing result are part of the contract. If the receiver rejects a size or
allocation, preserve that exact cause rather than reporting only the native
callback's generic failure status.

### A backend using the service

An Android17 protocol adapter can take a checked Parcel session directly. This
example decodes versioned field order; the application extent policy remains in
middleend:

```cpp
namespace middleend::contracts::os {

// Reduced to the scalar operation used by this adapter.
template<class R>
concept ParcelReadSession = requires(R& reader) {
    typename R::Error;
    requires std::is_nothrow_move_constructible_v<typename R::Error>;
    requires std::is_nothrow_destructible_v<typename R::Error>;
    { reader.read_i32() } noexcept
        -> std::same_as<std::expected<std::int32_t, typename R::Error>>;
};

} // namespace middleend::contracts::os

namespace backend::android17::view::detail {

struct WireRect final {
    std::int32_t left;
    std::int32_t top;
    std::int32_t right;
    std::int32_t bottom;
};

template<middleend::contracts::os::ParcelReadSession Reader>
[[nodiscard]] std::expected<WireRect, typename Reader::Error>
read_rect_fields(Reader& reader) noexcept {
    auto left = reader.read_i32();
    if (!left) return std::unexpected(std::move(left.error()));
    auto top = reader.read_i32();
    if (!top) return std::unexpected(std::move(top.error()));
    auto right = reader.read_i32();
    if (!right) return std::unexpected(std::move(right.error()));
    auto bottom = reader.read_i32();
    if (!bottom) return std::unexpected(std::move(bottom.error()));
    return WireRect{*left, *top, *right, *bottom};
}

} // namespace backend::android17::view::detail
```

`ParcelReadSession` explicitly specifies `Error` and every read operation used
here. The backend knows the protocol field order. The checked session knows
how to enforce its bounds and return its own exact error. No SDK object appears
in the adapter.

### Middleend Codec

Codec call state belongs in middleend: the borrowed Parcel, configuration,
retained byte/descriptor storage, Binder/FD owners, sticky first failure,
source/operation context, depth/step/allocation budgets, invocation, reset, and
invalidation. A Codec call legitimately needs owned state; that cost remains
explicit rather than being spread across facade objects.
The Parcel is borrowed, not retained: its owner must remain alive for every
use of the call, independently of the call's arena and retained resources.

Shared wire algorithms such as String8 handling use the declared Parcel
capabilities. A platform profile must establish the actual wire semantics;
being generic C++ is not evidence that an untested Android version supports the
same format. Versioned identities and private assumptions stay in backend
profiles, with no Android17 names embedded in generic algorithms.

Reset, a sticky failure, and release invalidate the documented decoded views
and retained resources. Ordinary view copies do not prolong their lifetime.
Do not reset implicitly before a write that may consume an earlier decoded
view. Preserve existing cursor behavior and explicitly state whether a failed
operation has consumed input or produced partial output.

## 9. Canonical values, configurations, and errors

Every public type still has one canonical owning scope. A component-selection
alias is useful composition; aliases re-exporting every format/code under
Configuration, Stream, and SDK scopes are not needed.

| Type category | Proposed owner and rule |
| --- | --- |
| Native Format, Direction, Usage, Status, resource view | Native component; preserve the exact selected type and unknown native values |
| Configuration and policy limits | The middleend service that applies them; pass-through services need no invented configuration |
| Validation failure | Middleend domain with closed factory-class codes |
| Contextual operation error | Middleend service; preserve the exact native/lower-service cause |
| Lifecycle state, portable input events, RGBA frame view | Canonical middleend subsystem value declaration, usable without SDK |
| Serialized codec artifact and ABI identity | Dependency-only subsystem contract shared by producer and consumer |
| Ownership and generally reusable utilities | Core |

`core::semantic::ParcelError` is removed from that namespace and directory in
the migration. It must not merely become the same mixed error vocabulary under
NDK. Native Parcel errors describe native failures. Bounds, malformed-data,
configured-limit, and read-session failures belong to middleend Parcel.

A middleend operation with both failure domains can return an exact
`std::variant<NativeParcel::Error, ParcelValidationFailure>` or a declared
diagnostic carrying that cause and bounded operation context. Codec may add its
own call/source context while retaining the lower Parcel cause. Distinct
domains are not flattened into `WireError`, `bool` plus a string, or a universal
`core::Status`.

This is an explicit proposed change to the current rule that frontend
validation uses backend status factories. Native categories still have one
identity. A middleend validation failure is a different domain, not a mirrored
native enum or a fabricated report that a native call occurred.

All exported C++ categorical codes remain closed factory classes. No public
integer/default construction, ordinal remapping, or implicit integer conversion
is introduced. Diagnostic access to an unknown native code remains explicit.
If an operation combines error alternatives that happen to have identical C++
types, construct its variant by alternative index.

The separately versioned C ABI uses its specified fixed-width status encoding;
that binary representation is not a second C++ category vocabulary. Conversion
belongs at that explicit ABI boundary and preserves the full typed cause in the
owning call state.

### What a stable frontend promises

The aim is stable SDK include paths, class/operation vocabulary, and ownership
semantics while implementations are selected or replaced beneath it. The
frontend returns the selected service's canonical types instead of inventing a
second vocabulary merely to hide their namespaces.

This does **not** promise a stable C++ binary layout across arbitrary template
selections. Moving a misplaced SDK/core type to its canonical middleend owner,
or changing an explicitly supplied backend template argument into a service
selection, can require a deliberate one-time source migration. Each such change
must be called out in its PR rather than concealed by permanent re-export
aliases. The separately versioned codec C ABI is the binary-stability boundary.

## 10. Stable codec ABI without an upward dependency

The earlier proposal placed the C ABI implementation around the SDK C++
frontend. The newer rule forbidding backend/middleend calls into frontend
requires changing that implementation ownership explicitly.

Proposed placement:

| Item | Placement |
| --- | --- |
| Canonical C declarations | `include/middleend/contracts/os/codec_abi.h` |
| Typed invocation contract | `include/middleend/contracts/os/codec.hpp` |
| Call/ABI behavior and resource state | Middleend Codec implementation |
| Exactly one selected set of C exports | A composition binding translation unit instantiating that middleend implementation |
| Existing public C include path | `include/sdk/os/codec_abi.h`, including the canonical declarations only |
| SDK C++ convenience calls | Thin facade over the selected middleend service |

The canonical C header contains only C-compatible fixed-width declarations,
status constants, and opaque `codec_call`/`codec_binder` types. It imports no
SDK implementation, selected provider, C++ container, native handle, or compiler
API. The SDK include facade adds no second implementation, forwarding export
chain, or duplicate type definition.

Generated code calls the middleend ABI. Generated C++ wrappers constrain its
declared Invocation contract and do not construct an SDK-owned call object.
The runtime relationship is:

```mermaid
sequenceDiagram
    participant F as SDK caller
    participant M as Middleend call
    participant G as Generated codec
    participant P as Parcel backend
    F->>M: invoke typed entry
    M->>G: call entry with opaque context
    G->>M: codec_v1_read_i32
    M->>P: declared native read
    P-->>M: exact native result
    M-->>G: C ABI status and value
    G-->>M: entry status
    M-->>F: typed result and retained cause
```

The caller's invocation scope keeps both the context owner and loaded module
owner alive until the entry returns; a bare function pointer does not retain a
DSO. The call's borrowed Parcel must also remain alive for its use. Generated
code may use the specified primitive ABI calls on that
context; it may not destroy/reset the context, retain it beyond invocation, or
start an unbounded nested top-level invocation. ABI crossings share the same
budgets, resource owners, and first-failure state. Asynchronous use requires a
separate future contract rather than accidental retention.
`codec_v1_reset` remains an owner operation between invocations; the restriction
on generated entries does not remove that existing symbol or change its
documented invalidation behavior.

The C export binding is compiled once with the artifact's selected middleend
Codec service. Its explicit configuration access is composition work; generic
backend and middleend implementations still do not include selection. Two
libraries must not silently compile conflicting selected implementations of the
same exports into one executable.

Only that binding's call factory creates a `codec_call` accepted by its exports.
Other generic Parcel/Codec template selections may coexist for typed use, but
must not manufacture an opaque call by assuming a layout or casting a different
service's state through `void*`. Invoking generated code through this C ABI
requires its exact selected binding.

Preserve the reviewed C symbol names, signatures, layouts, null/empty behavior,
status meaning, and ownership obligations. The baseline is the
[v1 declaration header at `266be22a`](https://github.com/jambonmcyeah/javaless/blob/266be22a14eb2020ebb2f9ca790322b7cf91e0b7/include/sdk/os/codec_abi.h),
under review in [PR #22](https://github.com/jambonmcyeah/javaless/pull/22).
Before claiming compatibility, compare those contracts and run their ABI and
behavior checks. If behavior or layout must change incompatibly, version the
ABI rather than retaining a misleading v1 label. Explicit conversion at this
binary boundary is permitted; the owning C++ call retains its full typed cause,
including unknown native diagnostics.

## 11. Lifecycle, callbacks, and the application boundary

Move the Activity session state machine, input gating/default Back behavior,
Context/Window policy, redraw coalescing, frame orchestration, deadlines, and
event-loop policy into middleend. Native event decoding, transport,
acknowledgements, and resource operations remain backend responsibilities.

Neither lower layer may name `sdk::Activity` or construct an SDK Context to
invoke application code. Instead, the application/executable owns an adapter
implementing a declared middleend callback contract. This adapter is outside
the backend and middleend:

```cpp
namespace middleend::contracts::app {

template<class R, class ContextService>
concept CreateReceiver =
    middleend::contracts::content::Context<ContextService> &&
    requires(R& receiver, ContextService context) {
        typename R::Error;
        requires std::is_nothrow_move_constructible_v<typename R::Error>;
        requires std::is_nothrow_destructible_v<typename R::Error>;
        { receiver.create(context) } noexcept
            -> std::same_as<std::expected<void, typename R::Error>>;
    };

} // namespace middleend::contracts::app

namespace middleend::app {

// Reduced consumer declaration; the state machine uses this portable seam.
template<middleend::contracts::content::Context ContextService,
         middleend::contracts::app::CreateReceiver<ContextService> Receiver>
class ActivitySession;

} // namespace middleend::app

// Application-side contract; SDK types are permitted at this outer boundary.
namespace app::contracts {

template<class A, class ContextService>
concept CreateCallback =
    middleend::contracts::content::Context<ContextService> &&
    requires(A& app, ContextService context) {
        typename A::CallbackError;
        requires std::is_nothrow_move_constructible_v<typename A::CallbackError>;
        requires std::is_nothrow_destructible_v<typename A::CallbackError>;
        { app.on_create(sdk::content::Context<ContextService>{context}) } noexcept
            -> std::same_as<std::expected<void, typename A::CallbackError>>;
    };

} // namespace app::contracts

// Application glue; not a middleend or backend implementation.
template<middleend::contracts::content::Context ContextService,
         app::contracts::CreateCallback<ContextService> App>
class ActivityAdapter final {
public:
    // A callback protocol uses one explicit associated error identity.
    using Error = typename App::CallbackError;

    explicit ActivityAdapter(App& app) noexcept : app_(app) {}

    [[nodiscard]] std::expected<void, Error> create(ContextService context) noexcept {
        return app_.on_create(sdk::content::Context<ContextService>{context});
    }

private:
    App& app_;
};
```

These reduced contracts cover creation; the complete adapter and session
declare their other callbacks just as explicitly. The middleend session
constrains and invokes its portable receiver contract without including the
application contract, adapter, or SDK. The associated `Error` is required by
the callback seam, not a redundant public re-export. The adapter contains no
lifecycle decision or validation policy.

The proposed application signature receives the shallow SDK Context **by
value**. An application may retain a copy of that view for later callbacks,
bounded by the session owner's lifetime. It must not retain the callback
parameter's address. This deliberately changes the old `on_create(Context&)`
usage: the [current demo](../examples/demo/main.cpp) stores `&context`, so its
caller and retained member must migrate together. A const-reference overload
can accept the value call but has the same prohibition on retaining that
parameter's address. The callback contract cannot prove this lifetime rule.

This permission concerns declared application callbacks, not a lower layer
registering an SDK implementation method as its internal engine. Application
callback code may call SDK APIs and thus reenter middleend normally. The rule
forbids a direct implementation dependency, not an application calling its own
SDK during an event.

Native Binder workers decode and retain a self-contained event, then enqueue it
through a declared sink. They do not run application callbacks on Binder
threads. Events queued beyond the native callback must own transferred Binder
and FD obligations; they cannot retain the incoming Parcel's borrowed storage.

Callbacks run serially on the application thread with no queue/native lock
held. Application callback dispatch is non-reentrant across lifecycle, draw,
input, and Back callbacks. Calls such as redraw or finish from a callback are
allowed but do not synchronously trigger another callback. A callback may not
reset, destroy, release, or replace an owner borrowed by its active operation;
the normal redraw/finish requests do not synchronously do so.
Publish each lifecycle state only after that transition's callback succeeds:
if pause succeeds and stop fails, the committed state remains paused and no
successful stop acknowledgement is sent. After a state is committed, a later
relayout or native-ACK failure reports that exact failure without rolling back
the state or replaying the successful callback.

For input, middleend invokes a delivery's callback once and requests an ACK of
its result. Callback failure requests an unhandled ACK before returning that
error. A retryable ACK result retains the delivery identity and callback outcome
as one pending ACK, blocks new receive, and retries without repeating the
callback. A terminal native ACK failure takes precedence; otherwise preserve
the original callback failure. The native component validates the outstanding
delivery identity and owns packet/FD mechanics.

Context borrows the session owner. Frame/input views have their explicitly
documented callback lifetime. Shutdown must stop new delivery, retire native
registrations, account for in-flight deliveries, drain/cancel owned events, and
then destroy the session/adapter/native owners. The current runtime retains
some callback objects until process exit; this proposal does not claim that
generic callback reclamation is already implemented.

### Drawing as an orchestration example

A middleend draw service performs configuration, allocation, map, callback,
unlock, presentation, and acknowledgement. Surface submission itself may pass
through to the native implementation. Its contract binds the exact selected
HardwareBuffer buffer/fence types; no void-handle conversion joins mismatched
components.

The error contract must describe partial success:

1. Explicitly unlock after the application callback, including callback failure.
2. If both callback and unlock fail, report the unlock failure with the selected
   hardware error intact. Do not present the frame.
3. If unlock succeeds but the callback failed, release the returned fence and
   return the callback error without presentation.
4. A successful present means submitted, not displayed.
5. If submission succeeds and `finishDrawing` fails, return that exact ACK error
   with the committed submission stage. Do not claim rollback or replay it.

Similarly, accepting `Context::finish()` requests a native action; it does not
immediately mark the Activity destroyed. A later lifecycle event drives that
transition. Removing a Looper owner does not by itself detach native TLS or
retire registered descriptors/userdata. The event loop checks cancellation after
every native poll result.

## 12. Compiler and runtime stay separate

The three roles apply to the compiler too, without confusing the SDK frontend
with an upstream compiler's AIDL frontend:

- CLI/build orchestration uses a bootstrap composition.
- Semantic schema construction, DEX/dataflow proof, target admission,
  compilation planning, and pipeline orchestration belong to the compiler
  middleend.
- AOSP parsing/decoding adapters, LLVM/LLD mechanisms, and native object emission
  remain backend facilities.
- Android17 method identities, argument slots, primitive equivalences, source
  locks, and private assumptions remain versioned backend/profile knowledge.
- Compiler IR and shared schema declarations form phase-private contract
  dependencies. Their consumers must not import a concrete controller to get a
  data record.

Accordingly, the portability work in
[PR #24](https://github.com/jambonmcyeah/javaless/pull/24) and
[PR #25](https://github.com/jambonmcyeah/javaless/pull/25) must be reviewed by
responsibility before its final home is chosen. A reusable dataflow analyzer
does not become a thin backend merely by moving to `backend/common`.

The runtime composition includes neither bootstrap composition nor compiler
IR/implementation targets. AOSP DEX parsing, LLVM, LLD, and vendored Binder stay
before exec. The replacement process uses project code, libc++, and Android
system/native facilities; generated modules use the narrow middleend C ABI.
No bootstrap pointer survives exec and no JVM, interpreter, compiler runtime,
or bundled third-party library enters the replacement process.

Sealed module loading follows the same division: native descriptor/library
operations in a backend; artifact policy, entry binding, and load orchestration
in middleend; public convenience entry points in SDK where needed. The loader
uses the inherited descriptor rather than reconstructing an executable image
after exec.

## 13. Validation, errors, and runtime cost

Middleend owns configured limits, public input validation, semantic validation,
state transitions, and cross-operation checks. Native leaves must still handle
the actual result of a native call safely: adopt and clean up any
ownership-bearing output even when the native status reports failure, avoid
dereferencing a null result, retain native error codes, and perform the cleanup
required by that native operation. Those are native ownership/result
postconditions, not a place to hide application policy.

Native identity and affinity checks necessary to address the intended resource
also remain there. For example, `ALooper_pollOnce` polls the calling thread; a
backend view must establish that it represents that thread's Looper before
using the operation. Public timeout/default policy still belongs to middleend.

If exposing a native operation requires an unsafe pointer or unbounded buffer,
the capability contract must make the lifetime/extent explicit. Moving checks
must not remove the information needed to perform the operation safely.

Malformed Parcel data, arithmetic needed before allocation/copying, and
recoverable native failures remain normal checked behavior in every build.
The request to make [PR #27](https://github.com/jambonmcyeah/javaless/pull/27)
validation debug-only applies to its redundant artifact/schema/ELF and sealed
file comparisons on compiler-produced modules. Those validation bodies should
be excluded with the C++ debug/release configuration. Descriptor retention,
native loading, symbol-resolution errors, and cleanup remain active in release.
This is separate from an APK's manifest/debug-signing label and does not disable
the compiler's semantic proofs or ordinary Parcel decoding checks.

Preserve the current error discipline: project functions are `noexcept`,
recoverable failures use `std::expected`, distinct domains use `std::variant`,
and unexpected dependency exceptions remain fatal unless a reviewed third-party
recovery boundary exists. Moving an old throwing call under a new `noexcept`
wrapper is not a migration. Error diagnostics needed on a resource failure must
not depend on another unbounded allocation.

A new layer does not justify hidden storage or dispatch. Views remain shallow
and `core::owned<T>` owns exactly one cleanup obligation. Pass-through services
preserve exact types. Small forwarding paths can inline. Real state such as
Codec arenas, event queues, and per-module entry tables is explicit and paid for
where the feature needs it, rather than added to every facade.

## 14. Component migration map

| Component | Middleend work | Backend work retained or clarified |
| --- | --- | --- |
| Audio | Configuration and reset-to-default behavior, buffer/time checks, property aggregation, contextual errors; native-shaped leaves may pass through | Native builder/stream calls, callback adaptation, resource/thread identity, exact status |
| Parcel and arrays | Configuration, checked sessions, import sequencing, collection allocation, array preflight/write algorithms | Native Parcel/scalar/string/bulk operations and resource adapters |
| Bundle | Generic checked reading and snapshot orchestration | Versioned layout/field interpretation through injected checked sessions |
| Codec | Call state, budgets, retained resources, invocation and diagnostics | Selected Parcel primitives; versioned wire/profile knowledge |
| Modules | Artifact policy, debug verification, entry table and load sequence | Descriptor, sealing, dynamic loader, and symbol mechanics |
| HardwareBuffer | Configuration, CPU access/layout policy, checked spans, contextual errors | Native allocation/reference/map/unlock/fence operations |
| Surface/drawing | Separate frame orchestration and callback ordering; submission may pass through | Stable submission primitives; private Android17 surface acquisition |
| Context/Window | Thread/live-session policy, finish rejection, extent publication, redraw coalescing | Checked Binder operations, native window/session ownership and events |
| Lifecycle/input | State machine, budgets/default Back, callback dispatch, ACK decisions | Versioned decoding, socket/FD mechanics, ACK transport |
| Looper | Public timeout conversion/defaults, interest/cancellation/loop policy where needed | Native TLS/refcount/poll/register/remove/wake mechanics |
| Compiler | Semantic analysis/proof and pipeline orchestration | AOSP/LLVM/LLD mechanisms and explicit versioned target knowledge |

This table is a target design, not a claim that those migrations have already
been completed. Existing correctness/ownership improvements remain useful, but
their contracts and actual callers must be rechecked under the new roles.

## 15. Reviewable implementation sequence after acceptance

1. **Codify the accepted rules and selection seams.** Update AGENTS, code
   standards, directory/build rules, and boundary checks. Define the middleend
   selection entry point and a small set of real contracts. Demonstrate both
   an exact-backend pass-through and a service with additional policy; do not
   generate speculative contracts for the entire Android SDK.
2. **Use Audio as a small composition pilot.** Preserve native category/status
   identities, select simple leaves directly, move existing configuration/checks
   into the appropriate middleend services, and make the actual SDK consumers
   forward through their declared service contracts.
3. **Migrate Parcel and Codec as a coherent dependency stack.** First establish
   native capabilities and error ownership; then shared Parcel algorithms and
   checked sessions; then Codec state/ABI; finally SDK and real backend callers.
   Retain efficient native bulk paths and the complete null/empty/resource tests.
4. **Reconcile compiler and module PRs.** Apply the accepted role/phase split to
   generation, DEX proof, native compilation, and sealed loading. Preserve the
   working-device reference and the accepted AIDL model work while adapting the
   review stack; do not use directory moves as a substitute for this review.
5. **Migrate hardware and the runtime graph in focused slices.** Reuse the
   corrected native ownership from #30/#31; move policy to middleend; introduce
   surface/frame orchestration; then integrate Context/Window/lifecycle and
   input through the same typed error/callback graph. Remove custom Canvas
   rendering; the demo owns its pixel algorithm.
6. **Finish the historical audit.** Revisit every pre-PR SDK/backend path and
   all of PR #11 against actual production consumers. A coverage inventory,
   alias removal, or passing header assertions alone does not close that audit.

Each PR includes its contract and actual constrained consumer, or is a clearly
ordered prerequisite to the consuming PR. Keep public API changes, ownership
changes, and dependency changes visible. Remove obsolete paths after callers
move; do not leave two competing implementations selected by incidental
includes. Keep unconverted recoverable exception paths explicit until their
whole caller chain is handled.

## 16. Evidence required for implementation PRs

Verification should target concrete risks, not reproduce the implementation:

- Compile and run the real middleend with an independent functional provider
  whose resource/error representations differ. Declaration-only fake methods
  are insufficient evidence for parsing or ownership behavior.
- Where the service contract admits pass-through, check the same consumer with
  an exact-backend selection. Policy services instead exercise their real
  middleend against the independent primitive provider. Consumers must not
  assume an implementation namespace, handle layout, error ordinal, or
  constexpr-only factory behavior.
- Reject missing operations, throwing operations, wrong result types, and
  incompatible associated resources at the actual concept boundary.
- Preserve successful paths and meaningful failures: unknown native status,
  validation before mutation, partial native output, callback/unlock ordering,
  exact-once cleanup, empty views, documented cursor behavior, and explicit
  invalidation/lifetime boundaries without dereferencing an expired borrow.
- Check native callbacks with SDK-free receivers, then separately check the
  application adapter and permitted SDK reentry.
- Keep generated ABI/layout/resource behavior checks and real native fixtures.
  Test both debug and release module behavior when implementing #27's policy.
- Enforce source/build boundaries and keep the post-exec linked-symbol audit.
  Source checks must allow a selected native type behind a middleend contract;
  they must not require a dummy wrapper or an extra runtime call.

Use the existing boundary tooling and clang-tidy for applicable policy checks;
do not create a second C++ semantic checker. C++26 and the pinned Clang toolchain,
`noexcept`, closed factory classes, and the
[ownership contract](OWNERSHIP.md) remain in force. Focused local checks are
followed by GitHub's build. Keep the authorized CI policy: no emulator jobs,
x86_64 APKs opt-in, and compiled-output caching.

## 17. Decisions requested in this design review

The proposed choices are:

1. Make the middleend a **contract-selected service role**, allowing direct
   backend types and forwarded contracts when sufficient, with selective
   composition within a family.
2. Keep separate native capability and middleend service contracts, with one
   acyclic composition per artifact and no lower-layer selection/SDK imports.
3. Move policy configuration/errors/values to their canonical middleend owners,
   preserve exact native identities, and document necessary one-time C++ source
   migrations rather than adding mirrored types or permanent re-export aliases.
4. Permit explicit identity-only SDK construction from the exact selected
   middleend view, with ownership transfers handled once by factories.
5. Move codec ABI behavior below the SDK while retaining its versioned binary
   contract and the public include facade. Generated code consumes middleend
   contracts directly.
6. Put callback adaptation in application glue, with middleend owning dispatch
   policy and backend callbacks targeting explicit sinks/read sessions.
7. Migrate complete vertical slices with actual consumers and independent
   evidence, then finish the historical audit.

Accepting this document establishes those architectural decisions. It does not
approve a particular implementation, mark the pending audit complete, certify
unbuilt WIP branches, or authorize merging code without the normal PR review.
