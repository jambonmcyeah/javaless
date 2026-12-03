# Input transport and dispatch

The input component has three separately reviewable layers:

| Layer | Responsibility |
| --- | --- |
| `backend/contracts/view/input_channel.hpp` | Portable component, provider, and callback requirements. It declares the exact `Status`, `Error`, and opaque `Event` names and the native operation signatures consumed by the frontend. |
| `backend/android17/view/input_channel.hpp` | Native Android 17 packet, descriptor, Binder-token, and acknowledgement operations. No application callbacks or SDK lifecycle policy. |
| `sdk/view/input_channel.hpp` | Selected frontend: validation, dispatch budget, callback invocation, acknowledgement order, and exact multi-domain error propagation. |

The component contract accepts independent providers. It does not infer a
component's types from incidental fields, import an SDK type, or require an
unrelated provider component. The frontend's template names that actual
provider concept. The callback requirement is a nonthrowing invocation returning
exactly `std::expected<bool, E>` with a nonthrowing movable error type. A plain
`bool` callback, a potentially throwing callback, and an unspecified empty
callback are not accepted. An explicit callback returning `false` leaves an
event unhandled.

## Ownership and native operations

Both native and frontend `InputChannel` values are trivial borrowed views.
Ordinary copies copy identity and never acquire or release it. A
`core::owned<InputChannel>` owns one release obligation; move and `detach()`
transfer that obligation, and reset/destruction release it once. Explicit value
construction wraps a native borrowed view without acquiring ownership.

The Android implementation uses one private state allocation per channel,
containing its descriptor, Binder token, name, outstanding delivery, and one
optional acknowledgement. The hot receive/acknowledge path does not allocate on
success. Callback dispatch is a constrained template call, with no
`std::function` or backend virtual dispatch.

`adopt_socket` returns an expected owner. It takes a separate descriptor
ownership obligation even if validation fails; do not pass an existing owner's
borrowed descriptor back to it. It checks `AF_UNIX` / `SOCK_SEQPACKET` and enables
nonblocking mode and close-on-exec before returning ownership. State allocation
failure is reported with the native component's allocation status. Error
diagnostic strings can allocate; unexpected allocation exceptions terminate at
the nonthrowing boundary.

The native-only `from_parcel` factory starts at InputChannel's initialized
marker. Its caller consumes an enclosing typed-object marker, if present. The
reader bounds the name to the size-framed core and requires the pinned layout
to end exactly after its Binder token. The NDK-returned descriptor and strong
Binder reference have temporary owners until validation succeeds. Failure
releases both and restores the entry cursor, including a nonzero entry
position. This follows the ownership rules for
[`AParcel_readParcelFileDescriptor` and `AParcel_readStrongBinder`](https://developer.android.com/ndk/reference/group/ndk-binder).

Replacement is a caller operation: obtain the new expected owner, check it,
then move it into the existing owner. The old channel survives every failed
factory call. Acquiring the new Binder reference before releasing the previous
owner also handles an aliased token correctly.

Descriptor, token, and name accessors borrow from the owner. Every view and
borrowed string must expire before its owner is released. Channel operations
require external thread serialization. A callback must not release, reset,
detach, or replace the owner that is dispatching it. This is an explicit
lifetime precondition; a borrowed pointer cannot make use after release safe.

## Dispatch and acknowledgements

`drain(callback, max_events)` defaults to 256 events. The frontend rejects an
empty channel or a zero budget before native I/O. It first retries a pending
acknowledgement, then repeatedly receives one event, invokes the callback, and
acknowledges that result. The callback borrows the event only for the invocation.

A receive returns one event or an empty optional for would-block. A successful
receive creates one outstanding delivery. Another receive before its
acknowledgement is rejected, including recursive dispatch from a callback.
Android acknowledgements must match that delivery's sequence and consumption
timestamp; a mismatched or repeated acknowledgement cannot retire it. The
backend never calls application code.

Each accepted event creates one FINISHED record containing its sequence,
handled state, and monotonic consumption timestamp. A single optional record
holds it during socket backpressure. No more events are received while it is
pending. Poll `POLLOUT` alongside `POLLIN` while `pending_acknowledgement()` is
true, then call `drain` again. This retries the record without repeating its
callback. A send failure preserves the pending record and native status.

The frontend result has error type `std::variant<Native::Error, E>`. Native
failure uses index 0; a callback failure uses index 1. Both retain their exact
types and payloads, even when those types are identical. A callback failure is
acknowledged as unhandled before it is returned. If acknowledgement also fails,
the native failure takes precedence. Backpressure itself is not a failure: the
unhandled acknowledgement remains queued while the callback error is returned.

Malformed and wrong-direction messages fail before application dispatch and
do not receive a fabricated FINISHED response.

## Application integration

Android action/flag translation remains in the versioned `sdk_input` adapter.
Public key and motion actions are closed factory classes. Unsupported actions
remain unhandled. The public key record preserves its diagnostic native flags
and separately carries the translated cancellation state.

Shared `sdk/view/input_dispatch.hpp` owns active-state gating and the default
Back policy. It invokes application input first. An unhandled, uncanceled Back
key-up invokes Back; unhandled Back calls Context.finish. Expected application
and service failures are returned unchanged. The runtime consumes the selected
input frontend and reports its exact native/callback alternatives directly;
it does not wrap those failures in a new `WireError`.

The legacy Context.finish implementation still converts its old Binder
exception path. Its complete replacement belongs to the coordinated static
Context/lifecycle seam change. The input transport tests do not establish that
legacy finish transaction's correctness. Other legacy Binder, WindowSession,
and ClientTransaction paths also retain `WireError` debt outside this component.

## Evidence and current limits

The independent fake provider exercises frontend validation, selected error
identity, duplicate variant alternatives, native/callback ordering, budgets,
pending acknowledgements, and acknowledgement-error precedence. Negative
fixtures reject missing component types, potentially throwing operations,
wrong result shapes, and potentially throwing callback-error moves.

Real host `SOCK_SEQPACKET` fixtures independently construct source-pinned
packets. They cover every truncated key/motion prefix, malformed events, native
and application failures, exact FINISHED records, ownership transfer,
backpressure, recursive receive, and mismatched/repeated acknowledgements.
The Parcel fixture injects NDK-shaped descriptor reads and tracks Binder
references to check rollback and owner replacement. Its fake descriptor slot
is deliberately not an Android ParcelFileDescriptor wire implementation.
The application fixture sends real socket events through the selected frontend,
SDK session and default Back policy, including returned failures and retry.

Genuine NDK compilation checks the Android declarations and runtime caller
integration. APK builds run in GitHub CI. Host fixtures and compilation do not
establish behavior on a new Android device.

The payload remains limited to the current primary-pointer frontend. Complete
pointer snapshots/history/device data, source-dependent coordinate transforms,
scroll/button delivery, batching, and resampling are still required by the
SDL3 port scope; this transport seam does not claim those APIs are implemented.
