# C++26 code standards

These standards apply to project-owned SDK, application, and native backend
code. All new code must follow them; migrate existing code incrementally as it
is touched. A repository-wide migration is not a prerequisite for other work.
Moving existing
experimental code into a versioned directory does not certify that it has been
fully modernized. Generated AIDL output and third-party dependencies retain their
own requirements; Python and shell build tools are not application code.

## Public API design

SDK features expose Android facilities. Shared C++ code supplies ownership,
validation, and composition around them. A custom renderer or replacement
service is outside the SDK's scope; an unsupported Android facility must remain
unsupported until a usable Android backend exists.

Shape the SDK roughly after Android's Java APIs: preserve familiar
responsibilities and operations for `Activity`, `Context`, `Window`, services,
resources, and the `app`, `content`, `view`, `graphics`, `media`, `hardware`, and
`os` domains.
The SDK provides C++ value types, ownership, and error handling rather than
reproducing Java object hierarchies. Public namespaces mirror their layers:
`sdk::<subsystem>`, `backend::contracts::<subsystem>`, and
`backend::<backend>::<subsystem>`, with `core` and `core::semantic` for neutral
utilities. [DIRECTORY_LAYOUT.md](DIRECTORY_LAYOUT.md) defines the corresponding
include and source paths. Types use `PascalCase`; functions, variables, enumerators,
and fields use `snake_case`; private fields end in an underscore.

Prefer small, typed contracts. Export semantic codes, flags, and formats as
closed classes with named nonthrowing factories returning the exact class type,
nonthrowing equality and value operations, and no public default/integer
construction or integer casts. Use `constexpr` factories in our implementations;
runtime-compatible factories are allowed and must not require immediate
evaluation. Internal representations can use private scoped enums. Use
`std::variant` for closed event alternatives, `std::span` for borrowed contiguous
storage, and `std::string_view` for borrowed text. Use strong types or explicit
units when two numeric values could be confused. Document the lifetime of every
borrowed view, handle, callback argument, and returned reference.

Give every public type one canonical owning scope. The selected backend
component's `Audio::Format` is the format type; frontend configuration records,
stream builders and streams refer to that exact type directly, without creating
`Configuration::Format`, `StreamBuilder::Format` or other redundant aliases. This rule applies to error and record types as well as
codes. Provider component aliases serve the distinct purpose of selecting an
implementation and remain appropriate. Use shared value types directly in
signatures where useful; do not add identity-only wrappers or domain tags.
Migrate existing redundant aliases when touching their APIs.

Keep backends thin. They implement native-shaped operations, platform transport,
resource ownership and necessary native status handling. The frontend owns
public configuration records, defaults, convenience operation aggregation and
validation policy. A native builder exposes individual setters; a frontend
`configure` checks its complete configuration before applying those setters.
The frontend must not become an alias for a backend that absorbed all of its
policy. Backend categorical parameters and results use their closed factory
classes as well: a thin native call takes `Audio::Direction`, not an integer
standing in for a direction. Define those classes once at the backend component
scope; keep native construction and integer conversion private to its native
calls. Frontends derive all categorical and error-code values directly from
those selected backend factory classes. Do not define mirrored frontend enums
or factory classes, invent a second backend vocabulary to preserve old frontend
labels, or map values through a second code identity. Frontend configuration and
property records store the backend's exact types; frontend signatures use those
types without redundant public aliases. Frontend validation uses the backend's
status factories, while reported backend categories and failures retain their
exact identities, including unknown values. A contextual frontend error record
may add an operation name; it must preserve the backend status itself. A status
chosen by frontend validation does not claim that a native call returned it.
Numeric quantities remain numeric. Wrap native statuses in a typed class,
preserve unknown native failures through an explicit diagnostic accessor, and
separate count-or-error results with `std::expected` instead of exposing a status
integer as a successful count.

Contracts check code factory call shape, not the `constexpr` spelling of a
declaration or every semantic property of a private representation. Write
constrained template parameters with their actual concept in the parameter list,
such as `template<backend::contracts::media::Audio::Provider T = backend::DefaultBackend>` or
`template<backend::contracts::ClosedCode Value, std::size_t N>`. Do not hide an available
constraint behind a bare `class` parameter or introduce a fake catch-all
concept. This applies to consuming class, function and alias templates. Keep
`requires` for relationships or operation-specific conditions that do not fit
the parameter list.

Concept definitions have a language-mandated exception, including concepts
composed from other concepts. [C++ `temp.concept`](https://eel.is/c++draft/temp.concept#4)
prohibits associated constraints on a concept definition. Therefore
`template<core::Reference T, Stream S> concept StreamBuilder = ...` is ill-formed;
the pinned Clang 21 compiler rejects it in C++26 mode with
`concept cannot have associated constraints`. Define prerequisite concepts in
the constraint expression instead, for example:

```cpp
template<class T, class S>
concept StreamBuilder = core::Reference<T> && Stream<S> && requires(const T& builder) {
    builder.open();
};
```

These prerequisites still constrain every use of `StreamBuilder<T, S>`.
Intentionally unconstrained negative test fixtures and genuinely generic
value/result aliases also retain bare type parameters. The primary `owned<T>`
template deliberately validates `Reference<T>` when its operations are
instantiated, so a resource factory can mention `owned<Self>` while `Self` is
incomplete; preserve that support.

Use `std::expected<T, E>` (`core::Result<T, E>`) for expected operational
failures. Give an API a domain-specific error type. If it has several distinct
possible error types, use `std::variant<ErrorA, ErrorB, ...>` as `E`; callers can
handle the alternatives explicitly with `std::visit`. Error alternatives should
carry the useful data for their case. A function with no success payload uses
`std::expected<void, E>`. The existing `Result<T>` default and `Status` alias keep
their common `Error` type during gradual migration; they do not require new APIs
to flatten distinct typed failures into one generic message.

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

SDK object types are non-owning reference views by default. Ordinary view copies
copy identity and metadata without acquisition, retention, or cleanup. Views
satisfy `core::Reference`: they are trivially copyable and trivially destructible,
support nonthrowing value operations, default-construct empty, and provide
`void release() noexcept` that invalidates the released view and safely accepts
an empty value. The empty state and resource semantics are reviewed obligations,
not properties the concept can prove.

Use `core::owned<T>` to hold an ownership obligation and call the view's `release()`
at destruction. Factories that acquire resources return
`std::expected<owned<T>, Error>`. Explicit `owned<T>::adopt(view)` accepts an
existing ownership obligation; `owner.detach()` transfers it without cleanup.
`owner.get()` and the lvalue conversion to `T` return ordinary borrowed views.
Views must not outlive their resources, and adoption must not manufacture an
extra ownership obligation from an existing borrow. Do not reintroduce `ref<T>`,
field inspection, or special borrowing constructors in frontend types.

Owners are movable and become empty after a move. A view may independently enable
owning copy construction with `void copy(T&) noexcept` and owning copy assignment
with `void copy_assign(T&) noexcept`. The copy constructor calls its hook on an
empty destination; assignment passes the existing destination to its hook. Both
receive a local shallow source view and must acquire the destination's independent
ownership obligation. Assignment handles aliasing safely, usually by acquiring
before releasing. Hooks used for language copying must be infallible; recoverable
duplication failures use an explicit `std::expected` factory instead. No hook
changes the meaning of ordinary view copying. See [OWNERSHIP.md](OWNERSHIP.md).

Raw pointers and references may represent borrowed ordinary data or C
interoperability; they do not imply ownership. Use standard RAII containers for
ordinary C++ storage. Avoid manual `new`/`delete`, paired cleanup scattered across
callers, and implicit ownership transfers. Destructors do not throw.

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

Compile project code in C++26 mode with Clang and `-std=c++2c`, the spelling
supported by the pinned NDK 30 Clang 21 toolchain and host Clang 21. The public
build guard requires `__cplusplus >= 202400L`. This is the compiler's C++26 draft
mode, not a claim that every C++26 language or library facility is implemented.
Check the [Clang implementation status](https://clang.llvm.org/cxx_status.html#cxx26)
and add a feature check when code starts requiring a new facility. Imported
libraries and generated AIDL bindings retain their existing language settings;
project-authored consumer tests exercise those headers in C++26 mode.

Use `[[clang::trivial_abi]]` and `[[clang::always_inline]]` directly, without compiler
portability macros. Apply forced inlining to small header-visible forwarding,
mapping, and accessor operations. A declaration alone cannot force an out-of-line
body into callers; keep heavy IPC/compiler leaves as ordinary calls unless a
measured reason justifies moving them. Public SDK builds must verify both C++26
mode and the library facilities they require, including `std::expected`.
Prefer the standard library, value semantics, range-based iteration, `constexpr`
where useful, `[[nodiscard]]` on fallible/ownership results, and const-correctness.
Do not introduce a complicated abstraction merely to use a new language feature.

Keep definitions small enough to review, separate policy from platform mechanics,
and prefer composition. Avoid macros for ordinary APIs, global mutable state,
unexplained literals, broad namespace imports in headers, and inheritance that
does not express a real interface. Limit preprocessor branches to build/platform
boundaries and genuinely required C interoperability.

Use four spaces for indentation and braces consistently. Project C++ headers
use `.hpp`; named backend composition files use `.h`, such as
`backend/ndk/ndk.h`. Upstream and generated headers retain their conventions.
Public headers use `#pragma once`, include what they use, and compile independently. Source files
include their matching public header first. Expose complete types only when the
contract requires them. Keep platform headers and implementation details out of
portable interfaces.

## Android and dependency boundaries

`include/core/`, `include/backend/contracts/`, and the SDK with a portable
selected provider compile on a host without an Android SDK. The frontend lives
in `include/sdk/<subsystem>/` and `src/sdk/<subsystem>/`; its only implementation
selection boundary is `backend/selected.hpp`.

Stable native wrappers live in `include/backend/ndk/<subsystem>/` and
`src/backend/ndk/<subsystem>/`. Their public contract headers live separately in
`include/backend/contracts/<subsystem>/`. NDK wrappers use public native APIs
and C++ ownership/error handling. Prefer them to reimplementing those APIs
through Binder. An API is usable only if its required objects can actually be
obtained after exec; a JNI-derived pointer is not an acquisition strategy.

Android 17 adapters, private types, transaction numbers, protocol snapshots,
parsing quirks, and discovery live under `src/backend/android17/<subsystem>/`.
Private declarations use `backend::android17::<subsystem>::detail`; `bootstrap/`
and `runtime/` role directories preserve the pre-exec/post-exec distinction.
Public versioned component declarations live in `include/backend/android17/`.
NDK wrappers may gate public API availability but cannot import these private
framework definitions. Version-independent composition support belongs in
`src/backend/common/<subsystem>/`; `common` is not a selectable backend.

These are the current named-backend rules. Earlier shared component folders and
the prohibition on a public `ndk/` directory are superseded. The dependency
boundary still rejects concrete backend imports from portable contracts and
SDK headers, except through the selected configuration.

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

Submit each component's contract before its backend implementation, or include
the contract and backend together. Submit the frontend after the contract and
backend are reviewable. Combining all three in one focused PR is also allowed.
Concepts, expected error/result shapes, ownership, and supported operations belong
to the reviewable contract; a backend implementation alone does not define it.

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
