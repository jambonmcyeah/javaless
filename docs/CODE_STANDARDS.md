# C++23 code standards

These standards apply to project-owned SDK, application, and native backend
code. All new code must follow them; migrate existing code incrementally as it
is touched. A repository-wide migration is not a prerequisite for other work.
Moving existing
experimental code into a versioned directory does not certify that it has been
fully modernized. Generated AIDL output and third-party dependencies retain their
own requirements; Python and shell build tools are not application code.

## Public API design

Shape the SDK roughly after Android's Java APIs: preserve familiar
responsibilities and operations for `Activity`, `Context`, `Window`, services,
resources, and the `app`, `content`, `view`, `graphics`, `media`, `hardware`, and
`os` domains.
The SDK provides C++ value types, ownership, and error handling rather than
reproducing Java object hierarchies. Public names live in `jl` and its
domain namespaces. Types use `PascalCase`; functions, variables, enumerators,
and fields use `snake_case`; private fields end in an underscore.

Keep the SDK focused on wrapping Android APIs and resources. Shared lifetime,
error translation, and lifecycle sequencing belong here; replacements for
Android's rendering or other service implementations do not. A Canvas API must
use a platform implementation such as an explicit libhwui backend. Until that
exists, expose the native buffer/mapping path and keep any software drawing
algorithms in application code, outside the SDK.

Frontend domain types are templates with a default provider parameter,
`template<backend::Backend T = DefaultBackend>`. One common
`using DefaultBackend = ...` declaration selects the provider composition for
each executable or library. The meaning of
`T` is consistent across `Activity`, `Context`, `Window`, resource facades, and
their domain values and errors. A resource facade selects its implementation
through an associated type of that provider. Neutral utilities such as `ref<T>`
and `Result<Value, ErrorType>` do not acquire an unrelated backend parameter.

The aggregate `backend::Backend` concept validates every provided component.
Declare `State`, `HardwareBuffer`, and `Parcel` aliases; `void` explicitly marks
an unsupported component. A frontend additionally requires the component it
uses. Resource-only providers need no context operations. Derive a mapping and
fence from the hardware owner, and a reader and writer from the Parcel owner,
instead of duplicating those aliases on the composition. Component concepts
have names such as `backend::Context` and `backend::HardwareBuffer`; concrete
classes live in implementation namespaces such as `backend::ndk`.

Defaults permit `HardwareBuffer<>` without spelling the provider. Class template
argument deduction may also permit ordinary declarations without `<>`, but
static member calls, base classes, and nested template arguments still need a
template-id or an explicit application alias. Do not promise that conversion
operators or default arguments make every C++ type context deducible.

Frontend and backend types stay distinct, including error codes, errors, and
descriptors. Generate corresponding domain-specific types from neutral semantic
definitions when possible. Error values have no fixed numeric ABI; derive their
correspondence at compile time instead of assigning magic numbers. A direct cast
requires a compile-time proof that the named meanings correspond. Otherwise use
a small inline semantic mapping. Preserve useful native diagnostic values as
payloads and move owned diagnostics rather than allocating a second copy.

Use closed classes for API codes. Named factories such as
`ErrorCode<>::invalid_argument()` are **`static constexpr` and `noexcept`**.
Construction and the stored representation stay private; expose equality but no
public integer construction or conversion. Apply `[[clang::trivial_abi]]` to these
small code value classes in both domains. Their internal discriminant is an
implementation detail, with no fixed numeric identity. Factories may run at
compile time or at runtime, including when a JNI backend
obtains a value only at runtime. Code values can be copied, compared, mapped,
and returned in runtime `std::expected` results. Mappings remain `constexpr`
where they must also accept runtime values.

Document backend requirements as C++ concepts that the frontend actually
consumes. Select one provider at build time; use direct static calls and inline
forwarding so the compiler can remove adaptation. Keep common frontend policy,
backend mechanics, and the explicit application integration boundary separate.

Prefer small, typed contracts. Use closed code classes instead of unrelated integers,
`std::variant` for closed event alternatives, `std::span` for borrowed contiguous
storage, and `std::string_view` for borrowed text. Use strong types or explicit
units when two numeric values could be confused. Document the lifetime of every
borrowed view, handle, callback argument, and returned reference.

Use `std::expected<T, E>` (`jl::Result<T, E>`) for expected operational
failures. Give an API a domain-specific error type. If it has several distinct
possible error types, use `std::variant<ErrorA, ErrorB, ...>` as `E`; callers can
handle the alternatives explicitly with `std::visit`. Error alternatives should
carry the useful data for their case. A function with no success payload uses
`std::expected<void, E>`. Explicitly preserve the selected provider in frontend
errors, such as `Status<T>` or `Result<Value, Error<T>>`; an explicitly selected
provider must not silently return the default provider's error type. Do not
flatten distinct typed failures into one generic message.

Check fallible return values, retain useful
native error codes, and explain the failed operation. Unsupported operations,
invalid state, invalid input, and permission denial are distinct outcomes. Add
more specific outcomes as real APIs require them; do not collapse every error
into a generic boolean. A default optional activity callback may do nothing; an
unimplemented system operation must never report success.

Every new project-owned function is `noexcept`. This includes helpers,
constructors, callbacks, and test code. Implicitly nonthrowing defaulted special
members retain their language-defined exception specification. Fallible APIs return
`std::expected<T, Error>`; a successful result and an error are separate states.
Use a `noexcept` factory returning `std::expected<Owner, Error>` when resource
acquisition or construction can fail. Keep the resulting owner move-only when
appropriate, with nonthrowing moves and destruction. Mark fallible results
`[[nodiscard]]` and handle them before accessing their values.

`throw` is prohibited in project-owned code. Use `std::terminate()` for an
explicit unrecoverable failure. `try`/`catch` is restricted to third-party
library calls whose exceptions we deliberately intend to recover from; anything
that throws in such a `try` block must come from a third-party library. Catch
those exceptions at the adapter boundary and convert them into explicit errors.
A dependency call may remain unwrapped inside `noexcept` when immediately
terminating the process on its exception is the intended behavior. Document
that policy at the boundary; it may be appropriate for unrecoverable resource
exhaustion or a violated internal invariant. It is not a substitute for returning
an error for malformed input, an unsupported operation, or an ordinary native
status failure.

For the current dependencies, treat unexpected exceptions as fatal by default.
Do not add a general catch-all conversion layer without a concrete recoverable
case. Convert the errors a library reports through its normal status/result API
into `std::expected`; an unexpected exception terminates at the nonthrowing
boundary.

Never let an exception escape through a C, JNI, Binder, application callback,
or SDK boundary. When an
allocation failure is recoverable, its error path must not depend on an
allocation that can fail again: prefer a typed error code, native status and
bounded owned diagnostic, with a nonallocating resource-exhaustion fallback.
Do not dereference an unsuccessful `std::expected` or use `.value()` as an
implicit throwing error handler.

Adding `noexcept` to a throwing implementation turns an uncaught exception into
termination. Choose that outcome deliberately or convert the actual error
propagation, and add a
focused failure-path check when changing a boundary. Existing experimental
exception-based interfaces are migration debt, not permission to introduce new
throwing functions. Migrate them incrementally as they are touched, with a
coherent error contract for their callers. Do not block unrelated feature work
on a complete conversion. Generated bindings and imported dependencies retain upstream
requirements, with project-owned wrappers enforcing the rule.

Use clang-tidy for any automated C++ policy checks; do not introduce another
checker or AST dependency for this purpose. Automation can check mechanical
properties such as a function's exception specification or an explicit `throw`.
It cannot decide whether recovering from a third-party failure is appropriate;
that decision remains part of code review. Checker implementation runs as
background work and must not block implementation or relax the rule when a
check is unavailable.

No callback may invoke application code while holding transport locks. Document
its thread and ordering guarantees. Project-owned callback contracts also
declare their nonthrowing behavior.

## Ownership and resource safety

Use RAII for file descriptors, native handles, mappings, buffers, fences,
subscriptions, streams, and locks. An owning resource should be move-only unless
shared ownership is an intentional part of its contract. A domain wrapper that
owns one native object can release that object directly in its destructor. Avoid
redundant `Handle` aliases and layers that merely obscure the domain type. When a
smart pointer is useful, a stateless lambda deleter expressed with `decltype` can
avoid a separate named deleter type. Use `std::shared_ptr` only when multiple
independent owners are necessary.

Use `ref<T>` consistently for borrowed SDK objects. It stores an actual reference
for ordinary data-owning types. Audited wrappers around one native resource
identity instead store a non-owning facade in a union and suppress its destructor.
Creating, copying, and destroying that borrow must not allocate, retain, release,
or add a pointer-to-owner indirection. This applies equally when a frontend owner
contains a backend owner by value. Annotate all required owner and borrow levels
with `[[clang::trivial_abi]]` and inspect generated code for supported Clang ABIs;
pointer-sized storage by itself does not establish a native-pointer call ABI.

Resource borrows expose const owner access so ownership cannot be released or
moved out. They still permit resource operations declared const by the owner.
The actual owner must outlive each use. An ordinary object's reference retains
its original binding, and assignment writes through where permitted. Never
silently rebind it. Use `->`, `*`, or `get()` where C++ cannot forward dot syntax
or template argument deduction. Standard library views and C interop pointers
retain their native conventions.

Avoid manual `new`/`delete`, naked owning descriptors,
paired cleanup scattered across callers, and implicit ownership transfers. Name
an explicit `release` or `adopt` operation when transferring ownership. A moved
resource must remain safely destructible. Destructors do not throw.

Validate sizes, bounds, alignment, overflow, wire tags, and state transitions at
untrusted-data boundaries. Do not reinterpret raw protocol bytes as C++ objects.
Use explicit byte decoding or `std::memcpy` for representation transfer where
appropriate. Do not retain pointers across `execve`; only validated serialized
data and intentionally inherited file descriptors survive that boundary.

## Idiomatic implementation

Aim for zero-cost abstractions: unused capabilities should impose no cost,
and the abstraction should compile to the equivalent direct operation where
practical. Prefer value types, RAII owners, `std::span`/`std::string_view`,
`constexpr`, and compile-time composition. Do not hide allocations, copies,
reference counting, type erasure, or virtual dispatch behind an apparently
simple operation. `std::expected` and `std::variant` represent values directly;
the particular payload types and operations still determine their costs.

Runtime work is acceptable when the requirement needs it, such as native
resource acquisition or a real polymorphic boundary. Keep that cost explicit,
use a narrow boundary, and measure meaningful rendering/input hot paths before
adding complexity. Existing interfaces migrate as they are touched; this goal
does not require a speculative template framework or an unrelated rewrite.

Compile project code with Clang and `-std=c++23`. Use
`[[clang::trivial_abi]]` and `[[clang::always_inline]]` directly, without compiler
portability macros. Apply forced inlining to small header-visible forwarding,
mapping, and accessor operations. A declaration alone cannot force an out-of-line
body into callers; keep heavy IPC/compiler leaves as ordinary calls unless a
measured reason justifies moving them. Public SDK builds must verify both C++23
mode and the library facilities they require, including `std::expected`.
Prefer the standard library, value semantics, range-based iteration, `constexpr`
where useful, `[[nodiscard]]` on fallible/ownership results, and const-correctness.
Do not introduce a complicated abstraction merely to use a new language feature.

Keep definitions small enough to review, separate policy from platform mechanics,
and prefer composition. Avoid macros for ordinary APIs, global mutable state,
unexplained literals, broad namespace imports in headers, and inheritance that
does not express a real interface. Limit preprocessor branches to build/platform
boundaries and genuinely required C interoperability.

Use four spaces for indentation and braces consistently. Public headers use
`#pragma once`, include what they use, and compile independently. Source files
include their matching public header first. Expose complete types only when the
contract requires them. Keep platform headers and implementation details out of
portable interfaces.

## Android and dependency boundaries

`src/sdk/` and the portable public headers compile on a host without an Android
SDK with a host provider. Stable NDK wrappers are backend implementations under
the backend include tree and `src/platform/ndk/`; they use public native APIs and
their own domain types and ownership/error handling.
Prefer those wrappers to reimplementing existing native APIs through Binder.
An available API is useful only if its required objects can actually be obtained
after exec; a JNI-derived pointer is not an acquisition strategy.

All version-specific adapters, private types, transaction numbers, protocol
snapshots, parsing quirks, and device discovery belong in
`src/platform/android17/`. A future platform version adds a separate backend
without teaching the portable SDK about its wire format. NDK wrappers may gate
public API availability, but they may not import private framework definitions.
The JNI reference backend is also version-independent. Application integration
may include both layers to translate callbacks and compose an executable; that
glue must not be mislabeled as a pure frontend or backend implementation.

AOSP DEX/LLVM/LLD and any semantic discovery representation belong to the pre-exec
compiler path. The runtime boundary is audited from the linked executable, not
only from source naming conventions. See [ARCHITECTURE.md](ARCHITECTURE.md).

The vendored Binder/libutils/libbase implementation can be linked into bootstrap
and host tests. Its independent Bazel targets also serve other projects. The
post-exec SDK should depend only on project code, libc++, and the phone's
system/NDK libraries wherever possible; no vendored dependency may cross that
boundary, including through static linkage. Generated reader DSOs import the
platform NDK Binder interface. Existing private platform graphics calls remain
explicit Android-version-specific adapters, with their own compatibility limits.

## Validation and truthful capabilities

Tests should cover behavior and risks: resource transfer, malformed buffers,
integer boundaries, lifecycle failures and ordering, callback re-entry,
cross-process handoff, compilation, and real protocol samples where available.
Test the SDK independently of Android; test each backend against its own source
locks and device evidence. The user-authorized framework corpus is checked in
under `tests/frameworks/` so CI can reproduce code-generation checks. Preserve
its exact bytes and provenance, identify every input by its hash, and distinguish
source/code-generation checks from real device round trips. Do not include
unrelated personal device files or entire ROM downloads.

Capabilities report implemented functionality, with device availability and
permissions checked separately. A declared enum, empty service class, or a
passing host build is not evidence that an SDL subsystem works. Update the
[full SDL3 acceptance matrix](SDL3_PORT.md) with evidence as implementations land.
