# C++26 code standards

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

Prefer small, typed contracts. Use scoped enums instead of unrelated integers,
`std::variant` for closed event alternatives, `std::span` for borrowed contiguous
storage, and `std::string_view` for borrowed text. Use strong types or explicit
units when two numeric values could be confused. Document the lifetime of every
borrowed view, handle, callback argument, and returned reference.

Use `std::expected<T, E>` (`jl::Result<T, E>`) for expected operational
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

Use RAII for file descriptors, native handles, mappings, buffers, fences,
subscriptions, streams, and locks. An owning resource should be move-only unless
shared ownership is an intentional part of its contract. Prefer `std::unique_ptr`
with a native deleter or a small purpose-built handle class. Use `std::shared_ptr`
only when multiple independent owners are necessary.

Use `ref<T>` consistently for borrowed SDK objects. It stores an actual reference
for ordinary data-owning types. Audited wrappers around one native resource
identity instead store a non-owning facade in a union and suppress its destructor.
Creating, copying, and destroying that borrow must not allocate, retain, release,
or add a pointer-to-owner indirection. This applies equally when a frontend owner
contains a backend owner by value. Annotate all required owner and borrow levels
with `[[clang::trivial_abi]]` and inspect generated code for supported Clang ABIs;
pointer-sized storage by itself does not establish a native-pointer call ABI.

An eligible owner opts in with a public
`static constexpr bool enable_resource_ref = true` and an explicit, nonthrowing
constructor taking `borrowed<Owner>`. Initialize its native member with
`source(&Owner::native_)`. Only `ref` can issue the token. Selecting an eligible
nested owner returns another construction token, never a naked owning value;
the nested owner's own constructor initializes its identity. Do not store or
export construction tokens. This protocol needs neither frontend/backend
friendship nor an external trait specialization. Existing private tag
constructors remain supported while their owners migrate.

A generic frontend computes its opt-in as
`ResourceReferenceOwner<BackendOwner>` and constrains its token constructor by
the same concept. Initialize the backend with
`backend_(source(&Frontend::backend_))`. A small ordinary backend does not become
a resource owner merely because it fits in one word. When a backend has ordinary
owning state or does not opt in, the same frontend declaration uses actual
reference storage and its real owner's destructor still runs normally. Opt-in
remains a semantic audit promise: C++23 cannot prove that an arbitrary private
member is just a resource identity or that a constructor has no ownership effects.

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

Use four spaces for indentation and braces consistently. Public headers use
`#pragma once`, include what they use, and compile independently. Source files
include their matching public header first. Expose complete types only when the
contract requires them. Keep platform headers and implementation details out of
portable interfaces.

## Android and dependency boundaries

`src/sdk/` and the portable public headers compile on a host without an Android
SDK. Stable NDK wrappers live in `include/javaless/ndk/` and
`src/platform/ndk/`; they use public native APIs and C++ ownership/error handling.
Prefer those wrappers to reimplementing existing native APIs through Binder.
An available API is useful only if its required objects can actually be obtained
after exec; a JNI-derived pointer is not an acquisition strategy.

All version-specific adapters, private types, transaction numbers, protocol
snapshots, parsing quirks, and device discovery belong in
`src/platform/android17/`. A future platform version adds a separate backend
without teaching the portable SDK about its wire format. NDK wrappers may gate
public API availability, but they may not import private framework definitions.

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
