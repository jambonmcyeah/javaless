# Native Looper API

`sdk::os::Looper<Provider>` provides thread event polling through a selected
backend. `backend::ndk::os::Looper` uses the public Android Looper API and works
with a Looper created after exec; it needs no Java object, framework discovery,
or compiler runtime. Both `NdkBackend` and `Android17Backend` select it. A
provider containing only a valid `Looper` component is also supported.

The component is optional. Link `//:sdk_looper` and `//:ndk_looper` for Android;
the latter links the platform `libandroid`. Portable contracts and the frontend
do not include Android headers. Values and errors belong to the selected
component, such as `Provider::Looper::Events` and `Provider::Looper::Error`.

## Ownership and thread association

`Looper<>::prepare()` creates or reuses the calling thread's native Looper and
returns `std::expected<core::owned<Looper<>>, Provider::Looper::Error>`. The owner
holds its own native reference in addition to the thread's association. Dropping
that owner therefore does not destroy the Looper still attached to the thread.
It also does not stop polling, detach the thread's Looper, or remove descriptor
registrations; remove registrations and coordinate shutdown explicitly.

`Looper<>::current()` returns a borrowed view, which is empty when the thread has
no Looper. Copies of a view copy only its pointer. Call `retain()` to acquire an
independent owner before a borrow crosses a thread or outlives its original owner.
Copying an existing owner also acquires a reference; moves transfer it. Releasing
an empty owner or view is safe. Releasing a copied borrow does not create a valid
ownership obligation: cleanup must consume a reference that was acquired.

Only the associated thread can call `poll_once()`. Polling a different thread's
Looper returns `Status::wrong_thread()` before invoking the native poll. Keeping
an owner alive permits another thread to call `wake()`, `add_fd()`, or
`remove_fd()`. These operations do not transfer the thread association.

Preparation requests support for registrations without callbacks. Android reuses
an existing thread Looper without changing its original preparation mode. If a
different library created a callback-only Looper first, descriptor registration
can fail; that native failure is returned instead of silently changing threads
or replacing the thread's Looper.

## Descriptor registration and polling

`add_fd(descriptor, identifier, events, data)` registers a borrowed descriptor.
The identifier is a nonnegative integer, including zero. Request input, output,
or both using the selected component's closed `Events` factories and `operator|`.
Zero interests and report-only error/hangup/invalid interests are rejected by the
frontend. Android reports those conditions automatically. Registering the same
descriptor again replaces its old identifier, interests, and userdata.

The Looper never closes a registered descriptor or owns its userdata. Remove the
registration before closing or reusing the descriptor number. `remove_fd()`
returns true when it removed a registration and false when none existed. A
concurrent polling thread may already hold a returned event: coordinate with it
before freeing userdata or interpreting a reused descriptor as the old resource.

`poll_once()` returns a variant containing `Wake`, `Timeout`, `Callbacks`, or
`DescriptorEvent`. A descriptor event preserves its identifier, descriptor,
event bits, and borrowed data pointer. `Events::native_bits()` retains unknown
bits for diagnostics. `Callbacks` covers callbacks registered by another native
subsystem; this initial API exposes descriptor registration without callbacks.
It does not provide an owning callback subscription or a message queue.

Timeouts use `std::optional<std::chrono::milliseconds>`: no value waits
indefinitely, zero checks immediately, and a positive value sets the native wait
timeout. Callback execution and scheduling can extend the elapsed call time;
this is not an execution deadline. Negative durations and values exceeding the
native integer range are rejected instead of wrapping into an indefinite wait.

**Check cancellation after every poll return.** Android may consume a wake while
also returning a descriptor, timeout, callback, or error. Waiting exclusively for
the `Wake` alternative can miss a stop request. The frontend calls `pollOnce`
once and returns; it does not retry callbacks or use `pollAll`.
[The event-loop example](../examples/looper/poll_events.cpp) demonstrates the
ordering with an atomic stop flag and a nonthrowing event handler.

Errors distinguish invalid state, wrong thread, invalid arguments, and native
failure. `Error::native_result` is present only when a native call returned a
failure integer, preserving values unknown to this SDK. The API does not infer
`errno` where the native contract does not promise it.

## Validation and remaining integration

`//:looper_test` uses a controlled C ABI fixture for reference accounting,
thread affinity, descriptor replacement and borrowing, native outcomes, wakeups,
and input validation. It uses real host threads and pipe descriptors, but it is
not an implementation of Android's event polling. The same focused suite runs
through `python3 tests/run_host_tests.py --looper-only` with Clang 21 available.

`//:looper_native_compile_test` compiles the backend, frontend, and example with
genuine NDK declarations. Host and Android provider-composition checks also
include the component. These checks do not establish device scheduling or
callback timing behavior. Integration into the application's existing lifecycle
loop and native sensor queues remains separate work.

Native behavior is documented in the
[Android NDK Looper reference](https://developer.android.com/ndk/reference/group/looper)
and the [platform header](https://android.googlesource.com/platform/frameworks/native/+/refs/heads/main/include/android/looper.h).
