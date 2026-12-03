# AAudio stream slice

This slice supplies real public NDK AAudio calls through a compile-selected C++
frontend. It supports PCM playback and capture, builder configuration and stream
opening, asynchronous start/pause/flush/stop requests, blocking or polling I/O,
state inspection and waiting, timestamps, buffer sizing, and actual stream/device
properties. It installs no callbacks and introduces no JVM or vendored library
into the replacement process. Android links the system `libaaudio`.

## Composition and ownership

A provider supplies `using Audio = jl::backend::ndk::Audio;` and the artifact
configuration declares `using DefaultBackend = Provider;` in `jl`. This selects
a thin native module with stream/builder identities, individual native setters
and queries, and typed native values from the installed NDK. The backend defines
`Audio::Direction`, `Format`, `SharingMode`, `PerformanceMode`, `Usage`,
`ContentType`, `InputPreset`, `State`, `Clock`, and `Status` as closed factory
classes in that canonical scope. Native enum parameters and results use these
classes directly. `Format::unspecified()` represents the native categorical
default; the named numeric `unspecified` sentinel remains available for rates,
counts and IDs. The backend has no public `Configuration` record or `configure`
operation.
`backend::media::Audio` checks this native operation shape, and `AudioProvider`
selects the module. These contracts remain module-local until audio is
integrated into the whole-provider contract.

Use `using Audio = jl::media::Audio<>;`. This real frontend defines
`Audio::Format`, `Direction`, `SharingMode`, `PerformanceMode`, `Usage`,
`ContentType`, `InputPreset`, `State`, `Clock`, and `ErrorCode` in one canonical
scope. Their closed `constexpr noexcept` factories remain callable at runtime.
The frontend also defines `Configuration`, `Properties`, `Timestamp`, `Error`,
`StreamBuilder` and `Stream`. Those contained types refer directly to the Audio
vocabulary; none re-exports duplicate nested aliases. Provider selection adds no
runtime provider object or dispatch table.

`Audio::StreamBuilder::configure` validates and applies the configuration.
`Audio::Stream` checks buffers and requested operations, decodes native property
and state values, and maps native statuses into `Audio::Error`. The backend
makes the individual AAudio calls. Native values come from named backend
factories. Native code classes have private 32-bit representations, no public
integer constructor or cast, and nonthrowing equality. Their only raw conversions
are inside the native calls. Unknown queried codes retain their identity and are
rejected by frontend decoding when no supported meaning matches. The contract
accepts runtime-only factories as well as constexpr NDK factories; mapping
helpers call them on use without imposing constant evaluation or lazy guards.

Native control operations return `Audio::Status`. Reads, writes and buffer-size
changes return `expected<int32_t, Audio::Status>`, so a failure cannot be confused
with a count. `Status::native_code()` is an explicit diagnostic accessor and
preserves unknown native errors. Native `create()` and `open()` also report this
typed status. An anomalous success status with a null output pointer remains a
failed acquisition with native code zero; the frontend reports `platform_error`
and never adopts a null resource. Stream/builders do not re-export code types.

```cpp
using Audio = jl::media::Audio<>;
Audio::Configuration config;
config.direction = Audio::Direction::playback();
config.format = Audio::Format::signed_i16();
config.channel_count = 2;
config.performance_mode = Audio::PerformanceMode::low_latency();
config.usage = Audio::Usage::game();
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
all numeric fields before changing the builder, then applies every field so a
reused builder does not retain a prior optional request. Native `open()` checks
actual device support. Query `properties()` after opening: sharing mode, device
selection and buffer capacity may differ from the request.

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
Errors retain the native result and a static operation name. Error classification
is a convenience; native error codes may evolve, and unknown errors remain
`platform_error()` with their original code. In particular, capture permission
failures are forwarded as the native failure; this slice does not infer a
permission denial from a generic unavailable/internal status or grant permission.

State-control calls request asynchronous transitions. Success does not mean the
stream has reached the final state. `wait_for_state_change(input, timeout)` waits
for a state different from `input`, not for a target state; a timeout remains an
error and the caller can query state again. `state()` reads AAudio's cached
client state. To refresh service-driven state while polling, call
`wait_for_state_change(Audio::State::unknown(), 0ns)` using the selected state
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

- 433 focused host assertions pass, covering ownership, native failures, checked
  close/retry, fatal cleanup rejection, partial transfers, buffer bounds and
  alignment, requested versus actual configuration, states, and timestamps.
  Separate native tests prove every setter makes one C API call and forwards its
  exact argument, while rejected frontend configurations invoke no setters.
  A separate provider with its own typed values and runtime-only factories
  exercises every mapping category and the frontend configuration, property,
  state, timestamp, transfer and error paths. Typed status regressions also
  preserve unknown control/count/close failures and retry ownership. This is a controlled provider fixture, not JNI device validation.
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
| `//:aaudio_native_compile_test` | Real NDK declarations/constants, frontend ABI probe, and example; both Android CI configurations build it. |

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
