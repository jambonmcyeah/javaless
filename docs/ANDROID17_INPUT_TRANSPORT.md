# Android 17 input transport

`backend::android17::view::detail::InputChannel` is the private adapter for the
pinned Android 17 InputTransport socket and InputChannel parcel layout. It uses
the platform NDK Binder API to receive a socket and its strong Binder token,
then reads `AF_UNIX` / `SOCK_SEQPACKET` messages without blocking.

## Failure and ownership contract

The `adopt_socket`, `read_from_parcel`, and `drain_events` operations return
`std::expected<T, InputError>` and are `noexcept`. The closed `InputErrorCode`
distinguishes malformed packets, unsupported message directions/types, invalid
channels, socket failures, peer closure, clock failures, parcel failures, and
recoverable callback failures. `native_status` preserves the original `errno`
or NDK `binder_status_t` when one exists. The diagnostic string adds context.
Unexpected allocation or callback exceptions terminate at the nonthrowing
boundary; ordinary transport failures return errors.

`adopt_socket` takes a separate descriptor ownership obligation even if
validation fails. Do not pass the channel's own borrowed `fd()` back to it.
The method validates the socket family and type, enables nonblocking mode and
close-on-exec, and only then replaces the existing channel.

`read_from_parcel` starts at the InputChannel's initialized marker; the caller
consumes an enclosing typed-object marker, if present. The reader bounds the
name to the size-framed core and requires the pinned layout to end exactly
after the Binder token. The NDK's returned descriptor and strong Binder reference
are owned temporarily until validation succeeds. On failure, both temporaries
are released, the original parcel position is restored, and the old channel
remains unchanged. This follows the ownership rules for
[`AParcel_readParcelFileDescriptor` and `AParcel_readStrongBinder`](https://developer.android.com/ndk/reference/group/ndk-binder).

The object exclusively owns its descriptor and token. Move transfers those
obligations; reset and destruction release them. The `fd()`, `token()`, and
`name()` accessors borrow from that ownership. Calls on a channel require
external serialization. A callback must not destroy, move, reset, or replace
the channel that is dispatching it.

## Dispatch and acknowledgments

`drain_events` processes at most 256 packets per call. A successful callback
returns whether the application handled the event. A recoverable callback
error returns `std::unexpected(InputError{...})`; the event is acknowledged as
unhandled and the error is returned to the caller. An empty callback also
leaves events unhandled. Callback arguments are borrowed for that call only.

Each accepted event creates one FINISHED acknowledgment containing its original
sequence, handled state, and monotonic consumption timestamp. A single optional
record holds an acknowledgment during socket backpressure. No more events are
consumed while that record is pending. Poll `POLLOUT` alongside `POLLIN` while
`wantsWrite()` is true, and call `drain_events` again to retry; this never repeats
the application callback. A send failure preserves the pending acknowledgment
and returns its native status. If both the callback and acknowledgment fail,
the acknowledgment failure is returned because the channel needs attention.

Malformed and wrong-direction messages fail before application dispatch; they
do not receive a fabricated FINISHED response.

## Compatibility and limits

The `readFromParcel`, `adoptSocket`, and `drain` wrappers preserve the older
runtime's boolean/string diagnostic convention while calling the typed
operations. Existing boolean-returning callbacks convert directly to a
successful expected result. These wrappers are temporary migration surfaces;
new adapter code uses the typed operations.

The existing callback uses `std::function`: its construction may allocate and
dispatch remains indirect. This compatibility cost is unchanged; a future
callback-interface change should be coordinated with the runtime caller.

The Android runtime's input and Back dispatchers also return `InputResult<bool>`.
Their SDK adapter maps a returned application input, Back, or default-finish
failure to `callback_failure()` with operation context and the original native
status before returning through the channel callback. That error therefore gets
an unhandled FINISHED acknowledgment. The framework's separate Back message
uses the existing main-loop error reporting outside this callback boundary.

This change preserves the current event payload and SDK translation. It does
not complete multi-pointer snapshots, source-dependent coordinate transforms,
scroll/button delivery, batching, or resampling. Those limitations remain part
of the input API review. Other legacy Binder/WindowSession/ClientTransaction
paths still use `WireError` and require a coordinated conversion of their
callers; this adapter no longer catches those project exceptions.

## Evidence

The socket fixture uses real host `SOCK_SEQPACKET` sockets and independently
constructed source-pinned packets. It covers malformed and truncated packets,
typed callback and socket failures, exact FINISHED records, ownership transfer,
and nonblocking acknowledgment retries. The parcel fixture injects NDK-shaped
descriptor reads and tracks Binder references to verify staged ownership,
rollback, failed replacement, and aliased-token replacement. Its fake descriptor
slot is deliberately not an Android ParcelFileDescriptor wire implementation.

The host fixtures validate these adapter contracts. A compile check with genuine
NDK headers checks the Android-facing declarations. APK integration runs in
GitHub CI; these checks do not establish behavior on a new Android device.
