# Hardware buffer views and ownership

The hardware-buffer component exposes stable Android NDK allocation, RGBA CPU
mapping, and sync-fence ownership through a generic frontend. Its three normal
SDK types are non-owning, trivially copyable views:

- `sdk::hardware::HardwareBuffer<T>` identifies a hardware buffer.
- `sdk::hardware::RgbaMapping<T>` identifies a live mapping and its byte span.
- `sdk::hardware::SyncFence<T>` identifies a sync fence.

`T` is the common provider composition, defaulting to `backend::DefaultBackend`.
The frontend stores the corresponding backend view by value and uses only its
checked component contract. Native pointers and file descriptors remain in the
explicit NDK backend API.

The public frontend header is `<sdk/hardware/hardware_buffer.hpp>`. The portable contract is
`<backend/contracts/hardware/hardware_buffer.hpp>`; its concrete NDK implementation
is `<backend/ndk/hardware/hardware_buffer.hpp>`. HardwareBuffer follows
`android.hardware`, while Canvas and geometry APIs remain in `sdk::graphics`.

## Select a component

Both `backend::ndk::NdkBackend` and `backend::android17::Android17Backend` supply
the real `backend::ndk::hardware::HardwareBuffer` component. A narrower provider
may supply just that component, and its selected configuration declares
`backend::DefaultBackend`.

The example's `backend.hpp` defines one provider with the NDK HardwareBuffer
component. It omits Context and Parcel. The build selects that
configuration with `JAVALESS_BACKEND_CONFIG`. The frontend checks the hardware component contract before using it; other
components do not need placeholder aliases.

Build the standalone Android example with the configured SDK/NDK toolchain:

```sh
bazel build --config=android_arm64 //:hardware_buffers_example
```

The example allocates and clears a small RGBA buffer. It does not create a
window or display the buffer. It is not included in the application's APK.

The frontend rejects zero width, height, or layer count before allocation. For
writable mappings, it requires `cpu_write()` and rejects `gpu_sampled()` before
calling the selected backend. These public configuration checks use that
backend's exact error-code factory and report native status zero. More specific
platform limits and native failures remain the backend's responsibility, and
their error payloads pass through unchanged.

Direct NDK allocation forwards dimensions to the native allocator and retains
its status. Backend format translation and mapping safety checks remain in the
native adapter: those protect direct native callers and the writable byte span,
including dimensions, row-stride overflow, format, layer count, and CPU access.

## Keep ownership explicit

Allocation returns `expected<core::owned<HardwareBuffer<T>>, Error>`. Check the
result, then move the owner out:

```cpp
auto allocated = Buffer::allocate(description);
if (!allocated) return std::unexpected(std::move(allocated.error()));
auto owner = std::move(*allocated);

Buffer view = owner.get(); // Copies identity; no acquire or release.
consume_buffer(view);      // The call does not extend its lifetime.
```

Destroying or resetting the owner calls the view's `release()` operation.
Ordinary view destruction does nothing. Copies become invalid when the
underlying resource is released; views do not track other aliases or perform
weak-reference checks. Do not release an ordinary borrowed copy while another
owner still represents that same reference.

HardwareBuffer supports owning copies: `auto second_owner = owner;` acquires
one additional native buffer reference. Copy assignment acquires the incoming
reference and publishes it before releasing the old one. SyncFence and
RgbaMapping owners are move-only; ordinary fence and mapping views are still
cheap to copy.

## Map and finish

A successful mapping retains its own buffer reference, so its owner can outlive
the original buffer owner. The mapped span includes row padding; use
`stride_bytes()` when addressing rows. Only single-layer RGBA8888 and writable
CPU mappings are implemented. A mapping accepts a borrowed acquire-fence view;
it does not consume that fence.

Default owner cleanup performs a synchronous unlock. To finish explicitly and
obtain an asynchronous release fence, consume the mapping owner:

```cpp
auto mapped = buffer.lock_rgba8888({Flag::cpu_write()});
if (!mapped) return std::unexpected(std::move(mapped.error()));
auto mapping = std::move(*mapped);
write_pixels(mapping.get());

auto released = mapping.detach().unlock();
if (!released) return std::unexpected(std::move(released.error()));
auto fence = std::move(*released);
```

Detaching empties the owner before `unlock()` invalidates the view. This avoids
later cleanup through a stale copy. Explicit unlock ends the mapping even when
the native call reports an error; any returned fence and the retained buffer
reference are then cleaned up. Previously obtained spans must not be used after
the mapping ends.

The NDK-only API can transfer a fence to a consuming native function with
`fence.detach().detach_native_handle()`. `SyncFence::release()` closes a fence;
it is not a transfer operation.

## Scope and validation

Frontend signatures use the selected component's actual `Error`, `Description`,
and `Usage` types directly. Use `T::HardwareBuffer::Description` and
`T::HardwareBuffer::Usage` in application records, and obtain their code values
from the backend's canonical classes. The frontend does not re-export these
values through a second set of `sdk::hardware` aliases. A description's format
and an error's code are identified by their actual stored field types:
`decltype(T::HardwareBuffer::Description::format)` and
`decltype(T::HardwareBuffer::Error::code)`. There are no domain tags or value
conversion tables.
A backend can map its private errors or native formats before exposing these
public values. The error, format, and flag code classes retain their closed
named-factory interfaces, and those factories can be called at runtime.

Resource views contain their selected backend view by value. This API cleanup
does not change their layout, retention, or cleanup obligations.

The focused host tests substitute the NDK hardware-buffer functions and use
real host file descriptors. They verify reference counts, view copies, owning
copies and moves, mapping cleanup, error paths, reentrant copy assignment, and
selection of actual exported value types, including a different backend representation
and runtime code-factory behavior. They do not validate a phone's allocator or GPU.
The actual Android headers and both supported compiler targets are checked
separately. Hardware buffers and CPU mappings alone are not a window, producer
queue, graphics swapchain, or completed SDL3 port.
