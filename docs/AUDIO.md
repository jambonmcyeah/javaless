# AAudio stream slice

This slice supplies real public NDK AAudio calls through a compile-selected C++
frontend. It supports PCM playback and capture, builder configuration and stream
opening, asynchronous start/pause/flush/stop requests, blocking or polling I/O,
state inspection and waiting, timestamps, buffer sizing, and actual stream/device
properties. It installs no callbacks and introduces no JVM or vendored library
into the replacement process. Android links the system `libaaudio`.

## Composition and ownership

The portable contract is `<backend/contracts/media/audio.hpp>` in
`backend::contracts::media::Audio`. The native implementation is
`<backend/ndk/media/audio.hpp>` in `backend::ndk::media`, and the frontend is
`<sdk/media/audio.hpp>` in `sdk::media`. Definitions and implementation sources
follow the `media` subsystem described in [DIRECTORY_LAYOUT.md](DIRECTORY_LAYOUT.md).

Both named compositions, `backend::ndk::NdkBackend` and
`backend::android17::Android17Backend`, supply the implemented Audio component.
An audio-only provider can instead declare
`using Audio = backend::ndk::media::Audio;`. The artifact configuration defines
`using DefaultBackend = Provider;` inside namespace `backend`. This selects
a thin native module with stream/builder identities, individual native setters
and queries, and typed native values from the installed NDK. The backend defines
`Audio::Direction`, `Format`, `SharingMode`, `PerformanceMode`, `Usage`,
`ContentType`, `InputPreset`, `State`, `Clock`, and `Status` as closed factory
classes in that canonical scope. Native enum parameters and results use these
classes directly. `Format::unspecified()` represents the native categorical
default; the named numeric `unspecified` sentinel remains available for rates,
counts and IDs. The backend has no public `Configuration` record or `configure`
operation.
All audio-specific contracts live in the `backend::contracts::media::Audio` namespace:
value concepts such as `Direction` and `Format`, the aggregate `Codes`, and
`Stream`, `StreamBuilder`, `Component`, and `Provider`. `Component` checks the
native operation shape, and `Provider` selects the module. This leaves the wider
`media` namespace available for other components. The frontend declares
`template<backend::contracts::media::Audio::Provider T = backend::DefaultBackend>`.
The aggregate `backend::contracts::Backend` also accepts an Audio-only provider;
the audio concepts retain their component scope.

Use `using Audio = sdk::media::Audio<>;` for the frontend and
`using Values = backend::DefaultBackend::Audio;` for the selected component's
factory classes. The frontend defines `Configuration`, `Properties`, `Timestamp`,
`Error`, `StreamBuilder` and `Stream`. Its fields and signatures use the exact
backend-owned value types. It defines no categorical or error-code classes and
re-exports none of the backend's types. Configuration, builder and stream scopes
also introduce no duplicate value aliases. Provider selection adds no runtime
provider object or dispatch table.

`Audio::StreamBuilder::configure` validates and applies the configuration.
`Audio::Stream` checks buffers and requested operations and aggregates native
properties. The backend makes the individual AAudio calls. Frontend code passes
backend categorical values directly, including the state passed to a wait and
the clock passed to a timestamp query. Unknown queried categories retain their
exact typed identities and remain queryable; there is no frontend encoding,
decoding or classification table. I/O still validates that the actual sample
format has a supported PCM layout before touching the buffer.

The contract accepts runtime-only factories as well as constexpr NDK factories.
Configuration defaults and validation call the selected factories at runtime
when needed; direct queries require no factory mapping. Native code classes have
private 32-bit representations, no public integer constructor or cast, and
nonthrowing equality. Raw conversions stay inside the native calls.

Native control operations return `Audio::Status`. Reads, writes and buffer-size
changes return `expected<int32_t, Audio::Status>`, so a failure cannot be confused
with a count. `Status::native_code()` is an explicit diagnostic accessor and
preserves unknown native errors. Native `create()` and `open()` also report this
typed status. An anomalous success status with a null output pointer remains a
failed acquisition with the exact `Status::ok()` code zero; the frontend retains
that failure and never adopts a null resource. Check the `expected` state to
determine success. Stream/builders do not re-export code types.

```cpp
using Audio = sdk::media::Audio<>;
using Values = backend::DefaultBackend::Audio;
Audio::Configuration config;
config.direction = Values::Direction::playback();
config.format = Values::Format::signed_i16();
config.channel_count = 2;
config.performance_mode = Values::PerformanceMode::low_latency();
config.usage = Values::Usage::game();
```

The checked creation/configuration/open sequence is in
[`open_pcm_output.cpp`](../examples/audio/open_pcm_output.cpp).

Builder and stream objects are non-owning views. Copying one copies identity
only. `create()` and `open()` return `expected<owned<View>, Error>`; owners are
move-only. Closing a stream invalidates every copy. Keep the owner alive while
any borrowed view is used. Ordinary view destruction performs no native call.

For checked close, detach the owner, call `close()` on the detached view, and
re-adopt that view if close fails. Successful close empties the view; failed close
preserves it for a retry. `release()` is the cleanup operation used by `owned`.
A native cleanup rejection terminates: silently discarding a still-live native
resource would lose its ownership obligation. The NDK's own implementation
rejects unsafe close, for example from a callback. This API does not register
callbacks; callers must still serialize cleanup against every other stream use.

## Configuration and I/O

Optional sample rate, channel count, device ID and buffer capacity use `nullopt`
for the platform default; explicit values must be positive. Configuration checks
all numeric fields and an explicit format before changing the builder, then
applies every field so a reused builder does not retain a prior optional request.
An absent format or `Values::Format::unspecified()` selects the native default;
an explicit invalid or unsupported PCM format is rejected before any setter.
Native `open()` checks actual device support. The frontend checks actual sample
rate and channel count while the acquired owner is active, so invalid numeric
properties release the stream before returning an error. Query `properties()`
after opening: sharing mode, device selection and buffer capacity may differ
from the request, and future categorical values remain intact.

Supported sample representations are signed native-endian 16-bit PCM, native
32-bit float PCM, packed 24-bit PCM, and signed native-endian 32-bit PCM. The
buffer span contains interleaved frames, each with one sample per channel.
Read/write validate the actual stream format and channel count, buffer size,
integer multiplication, direction, nonnegative frame count/timeout, and sample
alignment before calling AAudio. Packed 24-bit data has byte alignment. There is
no allocation, copying, conversion or silence padding in the I/O wrapper.

A zero timeout polls. Positive timeouts may still return fewer frames than
requested. The result is the actual complete frame count, including zero;
callers must not treat the untouched tail of an input buffer as recorded data.
`Audio::Error` retains the exact backend `Status` in `code` and a static
operation name; `error.code.native_code()` exposes its diagnostic integer.
Frontend validation selects an existing backend status factory, such as
`illegal_argument()` or `invalid_format()`. That local rejection does not mean
an AAudio call returned the status. Failures reported by the backend pass through
unchanged, preserving distinctions such as `would_block()` versus `timeout()`
and every unknown native failure. An impossible successful transfer count is
rejected with `Status::internal()`, rather than turning the count into an error
code. Capture permission failures likewise retain the backend's exact result;
this slice does not infer a permission denial or grant permission.

State-control calls request asynchronous transitions. Success does not mean the
stream has reached the final state. `wait_for_state_change(input, timeout)` waits
for a state different from `input`, not for a target state; a timeout remains an
error and the caller can query state again. `state()` reads AAudio's cached
client state. To refresh service-driven state while polling, call
`wait_for_state_change(Values::State::unknown(), 0ns)` using the selected state
type; it asks AAudio to process the server state without waiting. Timestamps
use either the monotonic or boot-time clock and may be unavailable until after
startup. Pause/flush on
capture streams return the native unsupported result. A disconnected stream
must be closed and reopened; the new stream can have different properties.

## Threading and remaining SDL work

The wrapper adds no mutex, worker thread, callback object or hidden scheduling.
The caller must synchronize native stream access as required by AAudio,
especially close versus reads/writes/state waits. Do not race builder mutation
with open. Borrowed copies do not make operations thread-safe.

This is the direct I/O path, not a complete SDL audio port. High-priority data and
error callback lifetime management, audio-device enumeration/change notification,
audio focus, permission requests, and integration into SDL's device lifecycle
remain work. AAudio itself does not enumerate devices; selecting a known device
ID is supported here. No behavior on a physical audio device has been verified
by host tests or compilation.

## Validation and build integration

Validation completed with the pinned Clang 21:

- 523 focused host assertions pass, covering ownership, native failures, checked
  close/retry, fatal cleanup rejection, partial transfers, buffer bounds and
  alignment, requested versus actual configuration, states, and timestamps.
  Separate native tests prove every setter makes one C API call and forwards its
  exact argument, while rejected frontend configurations invoke no setters.
  A separate provider with its own typed values and runtime-only factories
  proves exact value-type identity in frontend records and signatures and
  exercises configuration, property, state, timestamp, transfer and error paths.
  Regressions preserve distinct unknown state/property values, every named
  backend status, unknown control/count/close failures, and retry ownership.
  Explicit invalid/default formats and numeric-property failures retain frontend
  validation and cleanup checks. This is a controlled provider fixture, not JNI
  device validation.
- Production code and the composed frontend pass strict C++26 syntax checks for
  both `aarch64-linux-android37` and `x86_64-linux-android37`. A separate
  `aaudio_native_constants_test.cpp` checks the host fixture's constants against
  those genuine NDK headers.
- Twelve paired assembly comparisons cover native/frontend builder and stream
  identity and stream validity, plus the native code-class identity/factory
  boundary, on both ABIs. Each pair has identical instructions. The code classes
  remain 32-bit values and owners/views remain pointer-sized. Public
  control and I/O operations intentionally add checked frontend policy to the
  native calls and return typed errors.
- The existing portable/NDK include-boundary checker passes.

The focused host shim is a controlled C ABI fixture. It establishes wrapper
forwarding, bounds and ownership behavior, not Android audio-service behavior.
No full APK or device audio test was run for this slice. The audio-only provider
in `tests/backends/audio/config.hpp` does not invent unrelated components.

The Bazel targets are separate so unused audio support does not enter existing
SDK/application links:

| Target | Purpose |
| --- | --- |
| `//:audio_contracts` | Thin native component contracts. |
| `//:sdk_audio` | Compile-selected frontend; depends only on the contracts. |
| `//:ndk_audio` | Android NDK implementation, linking the system `libaaudio`. |
| `//:aaudio_test` | Linux host C ABI fixture and the real wrapper implementation. |
| `//:aaudio_native_compile_test` | Real NDK declarations/constants, frontend ABI probe, and example; each enabled Android CI configuration builds it (ARM64 by default, x86_64 by manual opt-in). |

Run the focused suite with `bazel test //:aaudio_test`. Without a Bazel dependency
build, `CXX=clang++-21 python3 tests/run_host_tests.py --audio-only` compiles and
runs the same production source and host fixture. The normal host runner also
includes it. The CI host job requests the standalone target explicitly, and the
Android jobs compile the native fixture without packaging it into the app.

The typed native API passed the focused host executable, include-boundary
checks, and production/frontend/example compilation against both actual NDK
targets via Clang. These checks cover this component; they do not claim a full
APK build or device audio execution. The Bazel target graph is also exercised by
the host and Android CI jobs described above.

`examples/audio/open_pcm_output.cpp` demonstrates checked builder configuration
and ownership transfer for stereo PCM output. It leaves stream startup, ongoing
I/O and thread synchronization to the application.

## Primary references

- [AAudio guide](https://developer.android.com/ndk/guides/audio/aaudio/aaudio)
- [NDK audio reference](https://developer.android.com/ndk/reference/group/audio)
- [AOSP AAudio C entry points](https://android.googlesource.com/platform/frameworks/av/+/refs/heads/main/media/libaaudio/src/core/AAudioAudio.cpp)
- The declarations and constant mappings are checked against the project's
  pinned NDK 30 `sysroot/usr/include/aaudio/AAudio.h`, targeting API 37.
