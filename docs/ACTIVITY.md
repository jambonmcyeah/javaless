# Selected application context and lifecycle

`content::Context<T>`, `view::Window<T>`, `app::Activity<T>` and
`app::ActivitySession<T>` use the same compile-time provider, defaulting to
`jl::DefaultBackend`. That provider supplies a component satisfying
`backend::Context`, including its associated Window, Error, Capabilities and
Extent types. A Context-only provider is sufficient; application lifecycle does
not require HardwareBuffer or Parcel aliases.

## Views and composition

Context and Window contain their concrete backend view by value. They are
trivially copied, non-owning views with no backend virtual calls, function tables,
hidden allocation or provider object. Ordinary copies do not retain the
referenced state. `release()` forwards the selected view's cleanup operation;
application code must not release a borrowed ownership obligation. The runtime
owns context/window state and keeps its storage alive for the entire session.
Backend invalidation can reject later operations while that storage remains
alive; it cannot make a dangling pointer safe after the state is destroyed.

Context returns Window by value and exposes the component's actual public error
and metadata types. `graphics::Extent<T>`, `os::Capabilities<T>` and
`os::Capability<T>` are aliases to those intentional exports. No domain tag,
ordinal mapping or wrapper solely for type identity is involved.

The runtime wraps its component using
`integration::ContextAccess::create<T>(backend_context)`. This is a composition
entry point, separate from ordinary application operations. Public Context and
Window have no backend-valued constructor or native-handle accessor. One
`JAVALESS_BACKEND_CONFIG` header declares the provider for the artifact; the
selected header remains the only frontend include boundary to implementations.

`Window::redraw()` requests a later frame; it must not call application code
recursively. Implementations may coalesce pending requests. `Context::finish()`
returns the selected backend's expected result, preserving its native status and
diagnostic rather than manufacturing successful service behavior.

## Application callbacks

Application callbacks retain a virtual interface so a platform entry point can
own a user-defined Activity. Only this application boundary is polymorphic;
calls from the application through Context and Window are statically selected.
Every callback is `noexcept` and uses the Context component's exported error.

```cpp
class MyActivity final : public jl::app::Activity<> {
public:
    Status on_create(jl::content::Context<> context) noexcept override {
        context_ = context; // Borrow the runtime-owned state for this session.
        return context_.window().redraw();
    }

private:
    jl::content::Context<> context_;
};

int main(int argc, char** argv) noexcept {
    return jl::app::run(argc, argv, std::make_unique<MyActivity>());
}
```

The selected integration defines `run<DefaultBackend>` and owns the application
object. The derived-object convenience overload transfers that ownership through
`Activity<Provider>` without changing the selected provider. Allocation failure
from `make_unique` reaches the example's `noexcept` boundary; recoverable platform
failures instead use expected results.

`on_create` receives Context by value. Input references and frame pixel spans
are valid only for the duration of their callbacks. A stored Context view is
usable only while its runtime-owned state remains alive. Callbacks run serially
on the application thread, outside transport locks.

## Lifecycle dispatch and errors

ActivitySession is a non-owning dispatcher with lifecycle state, not a resource
handle or another owner of the application. Its Activity and referenced platform
state must outlive it. It cannot be copied or moved while dispatch is in progress.
Callers serialize access; it does not add locks or cross-thread scheduling.

The public ActivityState code has named closed factories:
`constructed()`, `created()`, `started()`, `resumed()`, `paused()`, `stopped()`
and `destroyed()`. It has no default or integer construction and no numeric cast.

The dispatcher preserves the existing sequencing rules:

- First resume performs start followed by resume; resume after pause performs
  only resume, while resume after stop starts again.
- Stop pauses a resumed application before stopping it. Destroy performs any
  outstanding pause/stop before destruction; a merely created activity can
  destroy directly.
- Repeated completed pause, stop, resume or destroy is idempotent. Creation
  cannot repeat, and destruction requires successful creation.
- Input and Back require resumed state. Drawing is permitted while created,
  started, resumed or paused, and rejected while constructed, stopped or destroyed.
- Any recursive dispatch from an active application callback fails without
  invoking another callback. A reported failure clears the dispatch guard.
- A failed callback does not commit its transition. Earlier successful callbacks
  remain committed, so retry resumes at the last completed state.

Session operations return `expected<Value, Error>`, where `Error` is
`variant<LifecycleFailure, Context<T>::Error>`. LifecycleFailure carries a closed
shared code and a static diagnostic string view. Application failures retain
their actual exported error, including move-only payloads and native status.
The dispatcher does not require a backend error constructor or copy operation.
Integration code can visit either alternative's `message` for diagnostics while
retaining the variant for programmatic handling.

## Borrowed software frames

Canvas has been removed. `graphics::RgbaFrame<T>` is an aggregate containing
`span<byte> pixels`, the selected Extent, and `size_t stride_bytes`. It describes
RGBA8888 mapped storage for the current software callback and provides no paint,
rectangle, color, native-window, EGL or Vulkan interface.

ActivitySession validates positive dimensions, visible row size, byte stride,
overflow and available storage before calling `on_draw`. The final row needs
only its visible bytes, not trailing stride padding. The backend keeps the real
mapping alive until the callback returns and remains responsible for unlocking
and transferring release fences. A span describes a borrow; it never proves that
the underlying mapping is still alive.

This frame path supports the existing software demo. It is not the native-window
or GPU contract required for the full SDL3 port; those gaps remain listed in
[SDL3_PORT.md](SDL3_PORT.md).

## Validation scope

The focused core test exercises static view identity and exported types, backend
error preservation, frame bounds, lifecycle order/retries, callback re-entry,
handled input results and a non-aggregate move-only error. A separate compile
check covers `run(std::make_unique<DerivedActivity>())` on both Android ABIs.
These host and compiler checks do not establish Android device lifecycle,
service permission, rendering or SDL acceptance.
