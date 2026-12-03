# JNI backend and frontend fixture tests

The optional JNI component lives in `include/javaless/backend/jni/` and
`src/platform/jni/`. Its state and provider contain only backend-domain types,
JNI calls, and neutral C++ utilities. The Java fixtures and test harness remain
under this directory. Selecting Android 17 for the execve application does not
select this JNI implementation or retain a JVM after execve.

`backend/jni/config.hpp` declares the artifact's single composition alias:

```cpp
namespace jl {
using DefaultBackend = backend::jni::Provider;
}
```

Set `JAVALESS_BACKEND_CONFIG` to that header for every translation unit in an
artifact using this backend. Frontend classes such as `Context<>`, `Window<>`
and `ActivitySession<>` consume the same provider. Integration creates a
frontend context with `integration::ContextAccess::create(state)`; applications
receive `ref<Context<>>` through their activity callback. There is no backend
vtable, runtime backend selection, or public frontend accessor for backend state.
The provider satisfies `backend::Backend` and the consumed `backend::Context`
contract. Its `HardwareBuffer` and `Parcel` aliases are `void`, so frontend
resource operations are unavailable at compile time through this composition.

## Implemented calls

| Frontend operation | Java operation | Result |
| --- | --- | --- |
| Factory / `package_name()` | `Activity.getPackageName()` | One owned package-name copy, later returned as a borrowed view |
| Factory / `refresh_window()` | `Activity.getWindow()`, `Window.getDecorView()`, `View.getWidth()` and `getHeight()` | Last successfully read extent; zero represents an unlaid-out view |
| `Window<>::redraw()` / `request_redraw()` | Current decor view's `invalidate()` | Java accepted the invalidation request |
| `Context<>::finish()` / `request_finish()` | `Activity.finish()` | Java returned without a pending exception |

`Window<>::extent()` returns the cached frontend extent. Call the backend's
`refresh_window()` explicitly when the view size changes. Both Java getters
must succeed before the cache changes; failures preserve the previous extent.
Window and decor lookups are repeated so an old view is not retained.

The context facade stores one borrowed state reference inside its window.
`window()` returns `ref<Window<>>`; `capabilities()` returns a frontend value,
converted from a distinct backend-domain value. Copying the context preserves
the borrow. Assignment is disabled so it cannot accidentally copy backend
state through `ref`. No facade copy adds an owner, allocation, JNI reference,
or lifetime extension.

There is no Android event-loop integration, lifecycle callback registration,
pixel presentation, C++ drawing bridge, native window, input, graphics context,
audio, or service implementation. All broad SDK capabilities remain false.
The test drives `ActivitySession<>` explicitly; Android lifecycle events are
not wired by this component.

## Ownership and errors

Create, use, and destroy `backend::jni::State` on the same attached thread.
On Android, supply the Activity's UI thread. The component verifies thread
identity after creation; it does not query Android's Looper. Android requires
[`View.invalidate()`](https://developer.android.com/reference/android/view/View#invalidate())
on the UI thread. Keep the JVM and supplied `JNIEnv` alive until state
destruction. Cached getters and borrowed views follow the same serialized
lifetime contract; do not race them with refresh or destruction.

The factory and detailed operations return `std::expected<Value, Failure>`,
with distinct variant alternatives for invalid arguments, Java exceptions,
JNI statuses, null Java results, wrong-thread use, and invalid extents. The
provider maps these to its backend `Error`; the inline frontend maps that
result to the different frontend `Error<T>` type. The neutral semantic code
factory defines both domains, and a consteval named correspondence check
permits the direct representation conversion. Code values are made only by
named `static constexpr` factories; their private ordinals are not numeric SDK
identifiers. Error strings move across the frontend boundary.

Every JNI call that can raise an exception is checked before further work.
An exception is cleared and reported with the operation name; its Throwable,
Java message, and stack are not retained. A pending exception at entry is
consumed and reported before another operation runs. All project functions
are `noexcept`; unexpected C++ exceptions terminate. Destruction on another
thread violates the lifetime precondition and terminates rather than using a
foreign `JNIEnv`. Reported failures remain expected values. The component
neither attaches threads nor changes global Java exception handling.

Costs are explicit: one C++ state allocation, one Java global Activity
reference, one retained package string, seven cached method IDs, and bounded
local references during calls. The frontend context is pointer-sized. Cached
getters and frontend mappings inline. JNI work uses direct out-of-line leaf
calls; further body inlining across translation units requires LTO.

## Optional real-JVM test

With an installed Linux JDK and C++23 compiler:

```sh
python3 tests/backends/jni/run_jvm_fixture.py \
  --java-home "$JAVA_HOME" --require-jdk
```

The harness compiles three clearly marked synthetic Android Java classes,
then exercises the actual backend and frontend through a real JVM with
`-Xcheck:jni`. It writes temporary outputs and downloads nothing. `--cxx`
selects an installed compiler; without `--require-jdk`, an absent JDK is an
explicit skip.

The focused fixture covers real invocation counters, static frontend/session
composition, global-reference lifetime, Java failure recovery, null/type
validation, atomic extent refresh, pending exceptions, and foreign-thread
rejection. These host fixture checks do not validate Android behavior or the
Binder driver. The JNI backend does not define the application's `app::run`
entry point.

`//:jni_backend` builds the optional component; the historical
`//tests/backends/jni:jni_backend` label aliases it. Host builds require genuine
JDK JNI headers, and Android builds use the NDK sysroot. The fixture runner is
not part of the default APK dependency graph.
