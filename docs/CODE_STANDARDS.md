# C++23 code standards

These standards apply to project-owned SDK, application, and native backend
code. New code and substantial changes must follow them. Moving existing
experimental code into a versioned directory does not certify that it has been
fully modernized. Generated AIDL output and third-party dependencies retain their
own requirements; Python and shell build tools are not application code.

## Public API design

Use Android's familiar responsibility domains where they help developers find
functionality: `app`, `content`, `view`, `graphics`, `media`, `hardware`, and `os`.
The SDK provides C++ value types, ownership, and error handling rather than
reproducing Java object hierarchies. Public names live in `javaless` and its
domain namespaces. Types use `PascalCase`; functions, variables, enumerators,
and fields use `snake_case`; private fields end in an underscore.

Prefer small, typed contracts. Use scoped enums instead of unrelated integers,
`std::variant` for closed event alternatives, `std::span` for borrowed contiguous
storage, and `std::string_view` for borrowed text. Use strong types or explicit
units when two numeric values could be confused. Document the lifetime of every
borrowed view, handle, callback argument, and returned reference.

Use `std::expected<T, Error>` (`javaless::Result<T>`) for expected operational
failures. `Status` is `Result<void>`. Check fallible return values, retain useful
native error codes, and explain the failed operation. Unsupported operations,
invalid state, invalid input, and permission denial are distinct outcomes. Add
more specific outcomes as real APIs require them; do not collapse every error
into a generic boolean. A default optional activity callback may do nothing; an
unimplemented system operation must never report success.

Project-owned operations are `noexcept`. Fallible APIs return
`std::expected<T, Error>`; a successful result and an error are separate states.
Use a `noexcept` factory returning `std::expected<Owner, Error>` when resource
acquisition or construction can fail. Keep the resulting owner move-only when
appropriate, with nonthrowing moves and destruction. Mark fallible results
`[[nodiscard]]` and handle them before accessing their values.

Wrap dependencies that throw when their failures must be recoverable. Catch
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

Do not throw for project-owned operational failures, and never let an exception
escape through a C, JNI, Binder, application callback, or SDK boundary. When an
allocation failure is recoverable, its error path must not depend on an
allocation that can fail again: prefer a typed error code, native status and
bounded owned diagnostic, with a nonallocating resource-exhaustion fallback.
Do not dereference an unsuccessful `std::expected` or use `.value()` as an
implicit throwing error handler.

Adding `noexcept` to a throwing implementation turns an uncaught exception into
termination. Choose that outcome deliberately or convert the actual error
propagation, and add a
focused failure-path check when changing a boundary. The existing experimental
Parcel interpreter and runtime adapters still contain an exception-based
protocol; identify that compatibility code as migration debt and do not expose
it as a new SDK contract. Migrate these paths when they are substantially
rewritten. Generated bindings and imported dependencies retain upstream
requirements, with project-owned wrappers enforcing the rule.

No callback may invoke application code while holding transport locks. Document
its thread and ordering guarantees. Project-owned callback contracts also
declare their nonthrowing behavior.

## Ownership and resource safety

Use RAII for file descriptors, native handles, mappings, buffers, fences,
subscriptions, streams, and locks. An owning resource should be move-only unless
shared ownership is an intentional part of its contract. Prefer `std::unique_ptr`
with a native deleter or a small purpose-built handle class. Use `std::shared_ptr`
only when multiple independent owners are necessary.

Raw pointers and references may represent borrowed objects or C interoperability;
they do not imply ownership. Avoid manual `new`/`delete`, naked owning descriptors,
paired cleanup scattered across callers, and implicit ownership transfers. Name
an explicit `release` or `adopt` operation when transferring ownership. A moved
resource must remain safely destructible. Destructors do not throw.

Validate sizes, bounds, alignment, overflow, wire tags, and state transitions at
untrusted-data boundaries. Do not reinterpret raw protocol bytes as C++ objects.
Use explicit byte decoding or `std::memcpy` for representation transfer where
appropriate. Do not retain pointers across `execve`; only validated serialized
data and intentionally inherited file descriptors survive that boundary.

## Idiomatic implementation

Compile project code with `-std=c++23`. Public SDK builds must verify both C++23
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
