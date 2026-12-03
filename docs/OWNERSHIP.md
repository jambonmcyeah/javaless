# Reference views and `owned<T>`

SDK object types represent non-owning reference views. Copying a view copies its
native identity and any associated metadata; it does not acquire, retain, move,
or release the resource. `jl::owned<T>` stores one view and calls its `release()`
when ownership ends. The header is `javaless/core/owned.hpp`; the standalone Bazel
target is `//:core`.

This separates the ordinary type used by API calls from the lifetime obligation:

```cpp
void render(HardwareBuffer<> buffer) noexcept; // Ordinary borrowed view.

auto result = HardwareBuffer<>::allocate(description); // expected<owned<View>, Error>
if (!result) return std::unexpected(result.error());

auto buffer = std::move(*result);
render(buffer);             // Lvalue owner converts to its view; no acquire.
render(buffer.get());       // The same borrowing operation, spelled explicitly.
auto another_view = buffer.get(); // Copying this view does not extend lifetime.
```

The hardware names above illustrate the SDK API shape; backend-specific factories
are introduced with their component contracts and implementations. The core does
not depend on any Android API or backend type.

## The reference contract

`jl::Reference<T>` checks that `T` is a complete, mutable object type with:

- Trivial copyability and destruction.
- Nonthrowing default, copy, and move construction and assignment.
- A callable `void release() noexcept`.

The view author also guarantees these semantic properties:

- Default construction produces an empty value without acquiring resources.
- Ordinary copies preserve only identity and metadata. Destruction does nothing.
- `release()` relinquishes exactly the ownership represented by the view and
  invalidates that view. Calling it on an empty view is safe.
- Every borrow remains valid only while the resource and any required backing
  storage remain alive. A copied view does not extend that lifetime.

These semantic obligations cannot be proved by a C++ concept. A view can contain
several fields, private members, arrays, or another backend view. There are no
single-field restrictions, resource markers, borrowing constructors, reflection
helpers, or special frontend opt-ins.

An ordinary view's public `release()` is a low-level cleanup operation. Calling
it on a borrow while its owner remains live violates the ownership contract.
The type system cannot track that relationship without adding state or a
different access model. Prefer the owner's destructor or `reset()` for cleanup.

## Owner operations

| Operation | Behavior |
| --- | --- |
| `owned<T>{}` | Stores a default-empty view. |
| `owned<T>::adopt(view)` | Accepts an existing ownership obligation without acquiring another. |
| Move construction | Transfers the view and leaves the source default-empty. |
| Move assignment | Empties the source, publishes the replacement in the destination, then releases its previous view. Direct self-move does nothing. |
| `owner.get()` or conversion to `T` | Returns an ordinary view by value from an lvalue owner. |
| `owner->method()` | Calls through a const pointer to the stored view; it cannot replace the stored view. |
| `owner.detach()` | Returns the owned view and leaves the owner empty, without releasing it. The caller now holds the cleanup obligation. |
| `owner.reset()` | Empties the owner before releasing its previous view. |
| Destruction | Calls `reset()`, including for empty or moved-from owners. |

`adopt` is intentionally named and explicit. Do not adopt a borrowed copy as a
second owner: that would create two cleanup obligations without acquiring a
second native reference. Re-adopting the result of `detach()` is valid because it
transfers the existing obligation.

Borrowing operations are deleted for rvalue owners, including const rvalues.
This catches accidental borrowing from a temporary that is about to clean up:

```cpp
auto owner = obtain_owner();
use_view(owner);                         // Valid while owner remains alive.
use_view(obtain_owner());                // Rejected: temporary-owner conversion.
auto moved = std::move(owner);           // Ownership transfer, source becomes empty.
auto transferred = moved.detach();       // Caller must adopt or release transferred.
auto replacement = jl::owned<View>::adopt(transferred);
```

These checks do not track arbitrary saved views. Destroying, resetting, or
replacing an owner can invalidate every outstanding view. A const owner permits
borrowing; constness does not make the underlying platform resource immutable.

Move assignment publishes the new identity before invoking the old view's
cleanup. `reset()` publishes an empty identity first. Cleanup can therefore
observe the current owner state, and a reentrant `reset()` is not overwritten by
a delayed assignment after cleanup returns.

## Optional owning copies

Owners are noncopyable unless their view supplies the corresponding hook:

```cpp
void copy(View& source) noexcept;
void copy_assign(View& source) noexcept;
```

The hooks are independent. `copy` enables `owned<View>` copy construction;
`copy_assign` enables copy assignment. Missing hooks delete the respective
operation. A hook must return `void` and be nonthrowing; a potentially throwing
hook or one returning an error/result does not enable language copying.

The copy constructor default-constructs an empty destination view, copies the
source owner's identity into a local view, and calls
`destination.copy(local_source)`. The hook acquires the destination's independent
ownership obligation. It never receives the original owner's stored view, so the
hook's nonconst parameter does not remove constness from a const source owner.

Copy assignment calls `destination.copy_assign(local_source)` on the existing
destination. The hook is responsible for acquiring the incoming ownership and
releasing the old ownership. Acquire before release where native identities may
alias. Direct owner self-assignment is skipped; assignment between distinct
owners referring to the same native object still invokes the hook. The core
does not reset the destination before calling `copy_assign`.

For a native reference-counted object, the hooks typically perform an infallible
native retain. The view's ordinary copy constructor remains trivial and does no
retain. For fallible duplication, such as duplicating a file descriptor, expose
an explicit factory returning `std::expected<owned<View>, Error>` instead of a
copy hook. Do not silently turn recoverable duplication failure into termination
merely to provide language copying.

## Factories and layering

Views can declare a factory returning `std::expected<owned<Self>, Error>` inside
their own class definition. `owned` leaves its primary template unconstrained and
validates `Reference<T>` in operations after the view is complete. Do not add an
eager class-level concept or assertion that rejects these declarations.

Frontend resource views wrap the selected backend view to present the SDK's
operations. A frontend can transfer a freshly acquired backend view out of
`owned<BackendView>` with `detach()`, wrap that view, and explicitly adopt the
frontend result. No extra native retain or cleanup is required during the
transfer. Frontend signatures and records use public backend error and value
types directly from their canonical scope, without duplicate aliases or mirrored
factory classes. Only private implementation representations need conversion at
the backend boundary. A contextual frontend error can retain the backend's exact
status and add an operation name. Keep resource forwarding and necessary native
representation conversion paths small and header-visible so the compiler can
inline them.

Review a component's contract before its backend implementation, or submit both
together. The frontend follows the reviewed contract and backend. A focused PR
containing all three is also valid.

## Cost and validation

`owned<T>` stores only `T`; it adds no ownership flag, allocation, control block,
virtual dispatch, or reference count. It uses `[[clang::trivial_abi]]` and small
`[[clang::always_inline]]` forwarding operations. View size and native cleanup
cost still depend on the actual type. Attributes do not promise identical
generated instructions for every type and every call boundary.

Keep the empty-state check in `release()` header-visible, so destroying a moved-
from or detached owner can optimize to no work. Substantial nonempty cleanup can
remain an out-of-line platform call. A wholly out-of-line `release()` may leave
an unnecessary empty cleanup call even when its implementation is safe.

`tests/owned_test.cpp` covers unique and native-reference-counted ownership,
independent copy hooks, source snapshots, direct self-assignment, aliasing,
empty states, move and detach behavior, multi-field views, overloaded unary
address operators, incomplete factory declarations, temporary borrowing,
constant evaluation, and cleanup that observes or reenters an owner. The test
also checks the owner adds no storage to the pointer, integer, and multi-field
fixtures. These core tests do not prove Android runtime compatibility.
