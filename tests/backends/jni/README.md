# JNI reference backend for frontend tests

This optional backend implements the existing `javaless::content::Context` and
`javaless::view::Window` contracts by calling Java methods through JNI. It lives
entirely under `tests/`, has a Bazel `testonly` library, and is absent from the
production SDK and APK dependency graph. It does not define the production
`javaless::app::run` entry point or change the application's execve boundary.

## Implemented calls

| Frontend operation | Java operation | Result |
| --- | --- | --- |
| Factory / `package_name()` | `Activity.getPackageName()` | One owned package-name copy, returned later as a borrowed view |
| Factory / `refresh_window()` | `Activity.getWindow()`, `Window.getDecorView()`, `View.getWidth()` and `getHeight()` | Last successfully read extent; zero is a valid unlaid-out view |
| `Window::redraw()` / `request_redraw()` | Current decor view's `invalidate()` | An invalidation request was accepted by Java |
| `Context::finish()` / `request_finish()` | `Activity.finish()` | Java method returned without a pending exception |

`Window::extent()` has no failure channel, so it returns the cached extent.
Call `refresh_window()` explicitly when testing a size change. Both dimensions
must succeed before the cache changes; a failed refresh preserves the previous
extent. Window and decor lookup are repeated so an old view is not retained.

Borrowed SDK objects use the shared `ref<T>` API: `Context::window()` returns
`ref<Window>`, `capabilities()` returns `ref<const Capabilities>`, and the
frontend receives its context through `ref<Context>`. These aliases add no
owner, allocation, JNI reference, or lifetime extension. A caller uses
`context->window()->redraw()` to follow the same existing backend objects.

There is no Android event-loop integration, lifecycle callback registration,
pixel presentation, C++ `Activity::on_draw` bridge, native window, input,
graphics context, audio, or service implementation. Consequently every broad
SDK capability remains false. The test explicitly drives a portable
`ActivitySession`; it does not claim that Android lifecycle events are wired.

## Ownership and errors

Create, use, and destroy the backend on the same attached thread. On Android,
the caller must supply the Activity's UI thread: the adapter verifies thread
identity after creation, but does not query Android's Looper. Android requires
[`View.invalidate()`](https://developer.android.com/reference/android/view/View#invalidate())
on the UI thread. Keep the JVM and supplied `JNIEnv` alive until the backend is
destroyed. Cached getters and their borrowed views follow the same serialized
frontend lifetime contract; do not race them with refresh or destruction.

The factory and detailed operations return `std::expected<T, Failure>`, with
distinct `std::variant` alternatives for invalid arguments, Java exceptions,
JNI status failures, null Java results, wrong-thread use, and invalid extents.
The existing frontend's `Status` receives a corresponding common SDK error.
Every JNI call that can raise an exception is checked before further work.
An exception is cleared and reported with its operation name; the Throwable,
Java message, and stack trace are not retained. An exception already pending
on entry is consumed and reported before an operation runs.

All project-owned C++ functions are `noexcept`; unexpected C++ exceptions are
fatal. Destruction on another thread violates the lifetime precondition and
terminates rather than using a foreign `JNIEnv`. Reported operation failures
remain ordinary expected values. The adapter does not attach threads or change
Java exception handling globally.

Costs are explicit: one C++ backend allocation, one Java global Activity
reference, one retained package string, seven cached method IDs, and bounded
local JNI references during calls. The Window adapter is embedded in its owner.
There is no PImpl allocation, generic callback dispatcher, or extra virtual
interface beyond the existing frontend contracts and JNI itself.

## Optional real-JVM fixture test

From the repository root, with an existing Linux JDK and C++23 compiler:

```sh
python3 tests/backends/jni/run_jvm_fixture.py \
  --java-home "$JAVA_HOME" --require-jdk
```

The harness compiles three clearly marked Java fixtures whose class and method
signatures match the used Android APIs, then runs the actual backend through a
real JVM with `-Xcheck:jni`. It uses temporary output and downloads nothing. The
optional `--cxx` argument selects an installed compiler. Without `--require-jdk`,
an unavailable JDK is explicitly reported as a skip.

The focused test passed **39 checks** with GCC14/C++23 and the installed JDK21.
It covers real method invocation counters, shared frontend/session dispatch,
global-reference lifetime, Java failures and recovery, null/type validation,
atomic extent refresh, pending exceptions, and foreign-thread rejection.
**These are host fixture results, not validation on Android or a device.**

`//tests/backends/jni:jni_backend` also provides a manual, test-only Bazel C++
library. Host builds use the existing `rules_java` JNI headers target; Android
builds use the real NDK headers. The host Bazel build was verified with the
installed JDK21 selected explicitly:

```sh
bazel build //tests/backends/jni:jni_backend \
  --java_runtime_version=local_jdk --tool_java_runtime_version=local_jdk \
  --extra_toolchains=@local_jdk//:all
```

After configuring Android tools, the library can also be compiled with
`--config=android_arm64`. No Java code or JVM is added to the production APK.
Neither this library nor the fixture runner is part of the default test gate.
