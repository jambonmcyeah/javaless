# Activity lifecycle contract

`sdk::app::Activity` receives lifecycle, drawing, input, and Back callbacks on
the application's serialized dispatch thread. Its callbacks and the matching
`ActivitySession` operations are `noexcept`. Recoverable failures return
`core::Status` or `core::Result<bool>`; they do not throw. Unexpected dependency
exceptions terminate at the callback boundary.

## Completed states

`sdk::app::ActivityState` is a closed value class. Its named factories are
`constructed()`, `created()`, `started()`, `resumed()`, `paused()`, `stopped()`,
and `destroyed()`. There is no public default constructor, integer constructor,
or integer cast. Compare states directly:

```cpp
if (session.state() == sdk::app::ActivityState::resumed()) {
    // Active input and Back dispatch are allowed.
}
```

The state records the last successfully completed lifecycle callback. A failed callback
does not advance it. If a compound transition completes several callbacks
before a later one fails, the completed steps remain recorded. For example, a
resume that successfully starts an activity and then fails to resume it leaves
the state at `started()`. Retrying resume calls only the outstanding callback.

Creation requires a fresh session. Resume automatically starts a created or
stopped activity; stopping a resumed activity pauses it first; destruction
completes any necessary pause and stop before `on_destroy`. Repeating an already
completed start, resume, pause, stop, or destroy succeeds without repeating the
application callback while that state is current. Input and Back require the resumed state. Drawing is
available after creation until stop or destruction.

The Android 17 adapter translates framework lifecycle requests through the
source-pinned `TransactionExecutorHelper` paths. Its callback table carries the
nonthrowing member-function type. It preserves the framework's special
started-to-stopped and paused-to-resumed paths, stops on the first returned
failure, and lets the caller report only the requested framework transaction.

## Re-entry, borrowing, and service errors

An Activity and its Context must outlive their ActivitySession. Callback
arguments borrow storage only for the callback's duration. The caller serializes
all access; ActivitySession is neither a synchronization primitive nor an owner
of the supplied Activity or Context.

Every dispatch operation rejects re-entry while an application callback is
active. That includes an idempotent request for the current state. Returning a
recoverable error releases the dispatch guard, so a caller may retry without
leaving the session permanently busy.

Application callbacks propagate errors from `Context::finish()` and
`Window::redraw()` as expected results. Adding `noexcept` to the callback does
not change a returned permission, state, or platform failure into termination.
The current Android runtime's finish adapter already returns its legacy Binder
failure as a `core::Status`; its internal `WireError` conversion remains a
separate transport migration. This lifecycle change preserves that behavior
and does not claim the legacy runtime entry point or every service API has been
converted to a nonthrowing contract.

The existing callback object remains virtual. Closed state values and sequencing
are portable frontend responsibilities; this change does not introduce another
backend state vocabulary or change the drawing argument's representation.

## Verification

The portable SDK fixture checks valid transitions, failure retention, retry,
invalid-state guards, re-entry, and returned finish/redraw failures. Compile-time
checks reject invalid ActivityState construction and integer casts, require
distinct named states, and check every callback/session operation's nonthrowing
signature. The Android adapter fixture retains all 22 independently specified
traces from the pinned Java lifecycle helper, including failures of intermediate
callbacks. Tests no longer throw through application callbacks.

The focused host tests and a genuine NDK ARM64 compile check cover these source
contracts. Device lifecycle behavior remains an integration concern; GitHub CI
builds the APK.
