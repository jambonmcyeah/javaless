# Parcel codec boundary

Generated native codecs call the stable C interface in
`sdk/os/codec_abi.h`. Its implementation calls the selected
`sdk::os::Codec<>::Call` C++ frontend. The frontend uses a component satisfying
`backend::contracts::os::Codec::Provider`; the NDK implementation supplies native
Parcel operations, bounded decoded storage and resource ownership. Neither the
C declarations nor their frontend implementation imports Android headers.

The reusable native component is `backend::ndk::os::Codec`. Both `NdkBackend`
and `Android17Backend` select that same component. Android-version source
selection, schema discovery, projections and compilation remain outside this
runtime boundary.

## Explicit component contract

A provider supplies canonical `Parcel` and `Codec` components. `Parcel` satisfies
the existing complete read/write Parcel contract. `Codec` owns the following
types; frontends use those exact types without public re-exports.

| Name | Required public contract |
| --- | --- |
| `Status` | Closed factory values for success, invalid argument, Parcel failure, limit exceeded, invalid value, unsupported operation, invalid ABI, remote exception and resource exhaustion; nonthrowing equality and `diagnostic_code()` |
| `Error` | Nonallocating, nonthrowing copy/move; construction from `Status` and an operation name; owned bounded `operation()` and `operation_truncated()`; public `code`, `source_location`, `position`, `parcel_error`, `exception_code`, `service_specific_error` and `native_status` diagnostics |
| `Limits` | Seven explicit quantities: total retained bytes, string bytes, array elements, allocation count, resource count, depth and steps; construction from those seven quantities |
| `Binder` | A nonowning `core::Reference` with `valid()`; an empty view represents null |
| `Call` | A nonowning `core::Reference` with a fallible factory taking the selected Parcel view and explicit limits; all operations listed below return their declared results without throwing |

The total-byte limit counts every retained `allocate`/`retain` block: decoded
string bytes and terminators, array contents, nullable string-view descriptors,
C ABI descriptor arrays, and opaque Binder wrappers. The native string-array
reader retains one typed descriptor array directly; the C facade retains one
additional C-layout descriptor array when requested. Temporary NDK conversion
buffers and vector capacity are outside that retained-byte count; allocation,
resource and element limits separately bound their growth. A typed C++ result
can therefore fit a byte budget that is insufficient for its C representation.

`Call` explicitly provides validity, current limits, reset, checked result,
typed failure and source-location recording. Its operations cover cursor and
remaining bytes, seeking, depth/step accounting, bounded allocation, retained
interoperability storage, count checking, scalars, nullable strings and arrays,
Binder views, file descriptors and remote status headers. Read operations return
`std::expected<Value, Codec::Error>`; writes and control operations return
`std::expected<void, Codec::Error>`. Nullable decoded strings use
`std::optional<std::string_view>` and arrays use optional spans. The contract
checks each actual signature, including error identity and `noexcept`.

The generated-call seam is separately named `Invocation<Call, Entry, Value>`.
It requires the documented `result(operation)` and
`invoke(entry, value, operation)` operations, with exactly the same expected
error type and nonthrowing behavior. Its `decltype` expressions inspect those
explicit operations only. It has no requirement for a native handle, native
integer status, private helper or object layout. Generated wrappers constrain
their actual call parameter with this concept.

## Frontend and C interoperability

`sdk::os::Codec<T>::Configuration` owns defaults and their validation. Its call
factory takes the public `sdk::os::Parcel<T>` view. A narrow friendship passes
that view to the selected component without exposing a platform pointer.
An invalid configuration fails before resource acquisition. Zero optional
string, array, allocation and resource budgets are allowed; the overall byte,
depth and step limits must permit a meaningful call.

`sdk::os::CodecAbi::Call` owns the selected frontend call behind an opaque
`codec_call`. It supplies the `Invocation` adapter for C entry functions and
returns the exact selected component error. Its `c_handle()` exposes only the
stable opaque C identity. C exports validate C representations, call frontend
methods and translate results to the fixed ABI statuses. The fake-provider
tests deliberately use different status integers to check that this is a typed
translation rather than an integer cast.

An opaque `codec_binder` is a call-owned wrapper of a borrowed component Binder
view. It is neither an `AIBinder` declaration nor a reinterpreted platform
pointer. Keep the producing call alive while writing that handle into another
call. The public C interface keeps null and empty strings/arrays distinct and
does not contain C++ objects.

Compile `codec_abi_implementation` inside each consuming artifact with the same
`JAVALESS_BACKEND_CONFIG` used by its other frontend code. The `codec_abi` target
provides the portable declarations. The NDK component has separate
`ndk_codec_headers` and `ndk_codec` targets. No LLVM, compiler state or vendored
Binder implementation enters the C facade or native runtime component.

The C header's integer constants are ABI representations. C++ status APIs use
the closed component factories; the facade maps them explicitly. Recoverable
native/status failures and bounded-storage allocation failures are represented
as errors. Unexpected standard-library allocation exceptions retain the
project's fatal dependency-exception policy; the facade adds no catch-all
conversion layer, and its error objects do not allocate.

## Lifetime and failure rules

The context borrows its Parcel. Its `core::owned<Call>` owner releases decoded
storage, acquired Binder references and duplicated file descriptors, never the
Parcel. Ordinary call/view copies retain identity only. Serialize context use
and access to the Parcel's shared cursor.

The first failure is sticky. Subsequent generated invocations do not execute an
entry. Reset, failure or owner destruction invalidates decoded values and opaque
resource handles. A failed read can advance the cursor; a failed write can leave
partial Parcel data. Reset changes neither cursor nor Parcel contents. Callers
discard failed writes or reposition explicitly.

The C ABI preserves an unknown failure integer. The typed result represents it
with the closed `invalid_abi()` factory and retains the raw integer in
`native_status`. Known native Parcel and remote-exception diagnostics remain
unchanged. Operation names are captured before an entry can release decoded
storage, so a diagnostic can safely originate in a live decoded string.

## Wire evidence

Stable NDK calls implement primitive Parcel and native resource operations.
String8 is explicit AOSP wire adaptation: signed byte length, terminating NUL,
four-byte padding and little-endian word packing. A generation target must
establish compatible wire evidence before using it. Current host oracle tests
use the pinned Android 17 AOSP sources; moving reusable code does not establish
compatibility with an untested Android version. Android17 schema/projection
selection must remain explicit.
