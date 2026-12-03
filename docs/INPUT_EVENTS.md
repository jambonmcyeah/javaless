# Input event snapshots and Android 17 transport

The Android 17 input adapter consumes the window's `AF_UNIX/SOCK_SEQPACKET`
InputChannel. It decodes each complete dispatcher packet into an owned value
snapshot, acknowledges that packet once, and translates the snapshot to the
shared `jl::view::InputEvent` variant. The SDK does not reinterpret socket bytes
as an NDK `AInputEvent`.

This is input transport support for the SDL3 work. It does not implement input
device enumeration/hotplug, text composition, cursor APIs, a capture request
operation, or an SDL backend. Focus and capture changes reported by the
framework are delivered, including loss. Applications still decide how to clear
held keys/buttons when focus is lost.

## Shared values

`KeyAction`, `MotionAction`, and `ToolType` are closed value classes with named
`constexpr` factories, nonthrowing equality, and no integer constructors/casts.
Use `MotionAction::pointer_down()` rather than enum constants.

A `KeyEvent` preserves action, key/scancode, repeat count, flags, modifiers,
source, device/display identity, and event/down timestamps. The `multiple()`
action is represented if supplied; a key packet contains no Unicode text and
cannot stand in for an IME event.

A `MotionEvent` stores up to 16 `MotionPointer` values without allocation. Each
pointer retains its stable ID, tool type, original tool code, resampling flag,
and all supplied axes. Pointer indices are positions in this event only: use
`find_pointer_index(id)` to track a contact across reordering. For pointer-down
and pointer-up, `action_index` identifies the changing pointer in the current
snapshot. A cancel event preserves its full pointer set without synthesizing
individual releases. The event also carries button/action-button state,
modifiers, flags, classification, precision, device/display/source, down time,
and event time. Hover enter, hover move, and hover exit remain distinct; outside,
scroll, button press, and button release are not discarded.

Event timestamps are monotonic nanoseconds. Source, key/scancode, modifier,
button, classification, and axis identifiers retain Android's public numeric
metadata. Axis lookup accepts public `AMOTION_EVENT_AXIS_*` numbers in `[0, 63]`;
unrecognized axes are preserved. `device_axes.contains(axis)` distinguishes an
absent axis from a present zero. Out-of-range or absent value lookup returns
zero without accessing storage. An unknown manufacturer's tool value maps to
`ToolType::unknown()` while retaining `native_tool_type`.

`pointers()` returns a span into the event itself; its lifetime is the event's
lifetime. Copying an event copies its data, so the copy remains valid after the
original packet or callback ends. No Parcel, native input object, socket,
compiler object, or platform pointer appears in the shared event types.

```cpp
bool handle_motion(const jl::view::MotionEvent& event) noexcept {
    if (event.action == jl::view::MotionAction::pointer_up()) {
        const auto changed_id = event.pointer_data[event.action_index].id;
        // Stop tracking changed_id; other pointers can have changed indices.
        (void)changed_id;
    }
    for (const auto& pointer : event.pointers()) {
        const float pressure = pointer.axis_value(2); // public AXIS_PRESSURE
        const float horizontal_scroll = pointer.axis_value(10); // AXIS_HSCROLL
        (void)pressure;
        (void)horizontal_scroll;
    }
    return true;
}
```

## Coordinate spaces

The versioned decoder computes coordinate values according to the pinned AOSP
`MotionEvent` implementation. The shared header contains no wire offsets or
source-dependent transformation policy.

- `device_axes` preserves all original supplied values.
- `axis_value()` returns window-space X/Y, relative X/Y and orientation where
  appropriate; other axes retain their supplied values.
- `raw_axis_value()` uses the separate raw transform. Android calls these
  display-oriented values "compat raw"; they are not necessarily device values.
- `MotionEvent::x/y` are compatibility aliases derived from pointer zero.
- The optional cursor position has its own transformed coordinates. Android's
  NaN sentinel becomes an absent cursor position, not `(0, 0)`.

Absolute pointer X/Y use the window transform. Trackball coordinates omit its
translation. Joystick, touchpad, and relative-mouse sources bypass that transform.
Relative axes rotate/scale without the absolute offset. Orientation follows the
Android 17 support/directional flags, including its half-pi/full-pi ranges.
Transformed coordinates use AOSP's 1/1024-unit rounding. Pressure, tilt, distance,
scroll, generic axes and gesture axes are preserved without inventing values or
applying a coordinate transform to them.

InputTransport supplies one sample per packet. This adapter delivers every
sample independently; it does not coalesce samples into Java-style history,
predict samples, or resample them. The incoming resampled flag is preserved.

## Transport and failure contract

`decode_input_packet()` returns `std::expected<InputEvent, InputError>` without
borrowing the input span. It checks the exact fixed/variable packet size before
field access, pointer count, pointer ID range/uniqueness, pointer action index,
packed-axis capacity and canonical boolean bytes. Unknown message types and
wrong-direction FINISHED/TIMELINE messages fail explicitly. Unknown actions in
an otherwise valid packet remain unhandled at SDK translation.

`InputChannel::adopt_socket`, `read_from_parcel`, and `drain_events` return typed
`expected` failures. Legacy camel-case/bool facades adapt those errors to the
existing diagnostic string convention. Parcel import uses shared NDK Parcel
readers and NDK descriptor/Binder operations, rewinds on failure, closes any
temporary descriptor, releases temporary Binder references, and preserves the
previous channel until replacement succeeds.

A callback returns `InputResult<bool>`; legacy bool-returning callbacks convert
to successful results. A recoverable callback error acknowledges that event as
unhandled and then returns the error. Callbacks must not throw or reset, replace,
or destroy their channel. Unexpected exceptions terminate at the `noexcept`
boundary; ordinary malformed-input and native failures use `expected`.

Each accepted packet produces exactly one FINISHED with its original sequence,
handled state, and monotonic consume timestamp. At most one ACK is pending.
`EAGAIN` retains it and stops later packet consumption; `wantsWrite()` tells the
poll loop to include `POLLOUT`. Retrying an ACK does not repeat the callback.
Draining is bounded to 256 packets per call. Malformed packets get no fabricated
ACK. System-call failures retain `errno`, and NDK failures retain their native
status. Unexpected ancillary data and truncated/oversized datagrams fail before
any callback.

## Provenance and validation

The private layout remains under
`src/platform/android17/protocol/input-sources/`, with exact upstream URLs,
lengths and SHA-256 hashes in `sources.lock.json`. This change adds the matching
Android 17 `Input.cpp` and `MotionEventFlag.aidl` source snapshots for coordinate
semantics. Source snapshots are test/review inputs, not linked dependencies.
There is no inference that another manufacturer's changed wire layout matches
this pinned layout; incompatible packet shapes fail explicitly.

`tests/input_channel_test.cpp` uses independent publisher-side packet fixtures
and real Unix sockets. It covers maximal pointer/axis payloads, all truncated
prefixes of key/motion packets, metadata offsets, sparse/high-numbered axes,
pointer reordering, coordinate-source distinctions, pen orientation, control
loss, callback errors, ACK backpressure, peer closure, and native error codes.
`tests/sdk_input_test.cpp` verifies the shared snapshot, closed codes, actions,
ownership, metadata and bounds.

`tests/input_channel_parcel_test.cpp` uses a narrow NDK test overlay and real
`dup`/`close` to verify import rollback and ownership. Its scripted descriptor
slot is **not** an emulation of Android's PFD wire format. Real Android 37 NDK
headers are used separately for ARM64 and x86_64 syntax checks. These host checks
and source comparisons do not prove live-device/OEM compatibility or SDL
integration.
