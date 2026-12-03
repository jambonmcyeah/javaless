# HardwareBuffer component specification

HardwareBuffer wraps stable Android NDK allocation, CPU locking, and sync-fence
ownership. The frontend supplies configuration defaults, a writable RGBA view,
checked image bounds, and operation context. This specification defines the
portable seam before its concepts: an implementation must provide the named
types and operations below, without implicit discovery from record members.

## Component selection and canonical types

A provider declares `HardwareBuffer`, selecting one component. The portable
constraint is `backend::contracts::hardware::HardwareBuffer::Provider<P>`;
`Component<H>` checks the selected component itself. The production component
is `backend::ndk::hardware::HardwareBuffer`, shared by the NDK and Android 17
compositions. The frontend is `sdk::hardware::HardwareBuffer<P>`.

The selected component **defines** these public types in its canonical scope:

| Name | Required public interface and meaning |
| --- | --- |
| `Format` | Closed factory value, with `rgba8_unorm()` for the writable RGBA convenience. Other allocation formats may be supplied by the selected component. |
| `CpuAccess` | Closed frequency code with `none()`, `rarely()`, and `often()`. Read and write frequencies are separate values, not independent usage bits. |
| `UsageFlag` | Closed independent flag with at least `gpu_sampled()` and `composer_overlay()`. Component extensions retain this same type. |
| `Status` | Closed native result code with `ok()`, `invalid_argument()`, `invalid_handle()`, `not_supported()`, `bad_address()`, `overflow()`, and `no_memory()`, plus `native_code() -> int` for diagnostics. Unknown native failures retain their identity. |
| `Usage` | A value container described below; an empty set is valid. |
| `Description` | The exact native output record described below. |
| `Buffer` | An empty-safe, trivially copyable resource view for one buffer identity. |
| `Mapping` | An empty-safe, trivially copyable view for one native lock and its retained buffer reference. |
| `Fence` | An empty-safe, trivially copyable view for a completion fence. |

Every code, format, frequency, and flag factory returns its exact named type
without throwing. Equality is nonthrowing; public default/integer construction
and integer casts are unavailable. `constexpr` factories are permitted, but the
contract accepts runtime factories. Counts, byte sizes and file descriptor
identities remain numeric.

`Usage` defaults to no CPU access and no flags. It is nonthrowing to copy and to
construct from `initializer_list<H::UsageFlag>`. It supplies:

- `cpu_read()` and `cpu_write()`, returning the exact `H::CpuAccess` values;
- `set_cpu_read(H::CpuAccess)` and `set_cpu_write(H::CpuAccess)`;
- `supports(H::UsageFlag) -> bool` and `set(H::UsageFlag, bool)`;
- equality and union with another `Usage` value.

Union combines independent flags and chooses the stronger of the two known CPU
frequencies. Replacing a CPU frequency must clear the old masked value without
changing unrelated usage flags. The NDK implementation preserves unrecognized
native usage bits returned by a description; querying and round-tripping the
value does not discard or reinterpret them.

`Description` has `uint32_t` fields `width`, `height`, `layers`, and
`stride_pixels`, plus `H::Format format` and `H::Usage usage`. It is nonthrowing
to copy. It is an output record, has no allocation defaults, and has no aliases
for its fields. `Description<D, H>` validates each field against the explicitly
named type in **H**, not a type inferred from D's member declarations.

The same rule applies to `Usage<U, H>`, `Mapping<M, H>`, and `Buffer<B, H>`:
every dependent type comes from a name in this specification. Neither a
Mapping nor a Buffer needs aliases for Status, Format, Usage, or Fence. The
frontend configuration and error records use the exact component types and do
not re-export them through aliases.

## Native operations and ownership

All operations below are `noexcept`. All three views satisfy `core::Reference`:
ordinary copies borrow identity, default values are empty, and `release()` is
safe on an empty value. `core::owned<V>` represents an ownership obligation.

| View | Required operation | Result |
| --- | --- | --- |
| `H::Buffer` | `allocate(uint32_t width, uint32_t height, uint32_t layers, H::Format, H::Usage)` | `expected<owned<H::Buffer>, H::Status>` |
| `H::Buffer` | `valid() const` | `bool` |
| `H::Buffer` | `description() const` | `expected<H::Description, H::Status>` |
| `H::Buffer` | `lock(H::CpuAccess read, H::CpuAccess write, optional<H::Fence>) const` | `expected<owned<H::Mapping>, H::Status>` |
| `H::Mapping` | `valid() const` | `bool` |
| `H::Mapping` | `address() const` | `void*`; borrowed until unlock/release |
| `H::Mapping` | `unlock()` | `expected<owned<H::Fence>, H::Status>`; consumes the lock even on failure |
| `H::Fence` | `has_fence() const` | `bool`; false means completion is already signaled |

Buffer may additionally implement the existing `core::owned` copy hooks
`copy(Buffer&)` and `copy_assign(Buffer&)`. The frontend forwards each hook only
when it exists. Mapping and Fence owners are move-only. No native pointer or
file descriptor escape is required by the portable contract.

The NDK backend adds explicit native handle/fence interoperation for private
platform adapters. It does **not** expose raw descriptor allocation or raw
integer format/usage overloads. Its named format factories cover the formats
in the pinned NDK 30 header; its independent usage factories include the named
NDK vendor bits. Native construction and conversion stay private to the
component. Typed descriptions preserve unknown reported formats as well as
usage bits, and allocation can round-trip those values unchanged.

Allocation adopts any returned native reference before checking the status,
so a failing native call cannot leak a partial result. A successful allocation
with no handle reports `Status::bad_address()`. Native lock retains one buffer
reference, forwards the requested CPU frequencies and borrowed acquire fence,
and returns an address and an ownership obligation. It performs no RGBA format
selection or image-size arithmetic. A successful lock with a null address is
unlocked and released before returning `bad_address()`.

Mapping cleanup uses a null native fence output, which waits for completion,
then releases the retained buffer. Explicit unlock consumes the lock first,
adopts any returned fence, and preserves the native status. On failure, both
the fence and retained buffer are cleaned up. Releasing a fence closes its file
descriptor; detaching its native handle transfers it without closing it.

The native API contract is documented in the pinned NDK's
`android/hardware_buffer.h` and the [NDK reference](https://developer.android.com/ndk/reference/group/a-hardware-buffer).
These are stable NDK operations; device allocator/GPU support for a particular
format and usage combination remains a native result.

## Frontend policy and behavior

The SDK buffer is itself a non-owning view. Its nested `Mapping` and `Fence`
are actual frontend views, not aliases of complete backend implementations.
A mapped span includes row padding; `stride_bytes()` addresses successive rows.
The frontend Mapping stores those checked bounds alongside its selected native
mapping. Native Mapping supplies only the native address and lifetime.

`Configuration` belongs to the frontend. Width and height default to zero,
layers to one, format to `H::Format::rgba8_unorm()`, and usage to an empty set.
`MappingConfiguration` defaults to `H::CpuAccess::none()` for read access and
`H::CpuAccess::often()` for write access. Application code chooses the required
allocation usage explicitly:

```cpp
using Buffer = sdk::hardware::HardwareBuffer<>;
using Component = backend::DefaultBackend::HardwareBuffer;
Buffer::Configuration configuration{.width = 64, .height = 64};
configuration.usage.set_cpu_write(Component::CpuAccess::often());
auto allocated = Buffer::allocate(configuration);
if (!allocated) return std::unexpected(allocated.error());
auto buffer = std::move(*allocated);
auto mapped = buffer->lock_rgba8888();
if (!mapped) return std::unexpected(mapped.error());
auto mapping = std::move(*mapped);
```

`lock_rgba8888` rejects read-only requests, non-RGBA formats, multiple layers,
zero dimensions, a stride narrower than the width, and size multiplication
that cannot fit `size_t`, before native lock. It never constructs an unchecked
span. The caller must serialize overlapping writable mappings, keep borrowed
views/fences alive, and request read access before reading mapped bytes. A mutable
C++ span cannot enforce write-only access in its type. The mapping retains its own buffer reference and may outlive
the original buffer owner.

Allocation rejects zero width, height or layers before calling the selected
allocator. It imposes no invented maximum dimension: nonzero platform-specific
limits remain native results. Writable RGBA mapping validates known CPU access
frequencies and checks that allocation usage allows the requested read/write
access before the selected lock. Rarely/often are access hints, not permission
levels; either allocated frequency permits either requested frequency. An
unknown reported CPU category remains intact in `description()` but is not
guessed to permit a writable span.

Direct native allocation continues to forward dimensions and preserve native
validation/status. A locally produced Status has the same identity as the
selected factory's value; its diagnostic native code does not imply a native
call occurred. The frontend operation name identifies the validation step.

The frontend `Error` adds a static operation name and diagnostic `message()`
to the exact `H::Status code`. It does not classify a native error into a second
code identity or allocate a diagnostic string. A failed backend operation keeps
its status unchanged, including failures not known to this version of the SDK.
Local validation also uses the selected component's named Status factories.

Explicit asynchronous completion consumes the mapping owner before unlocking:

```cpp
auto released = mapping.detach().unlock();
if (!released) return std::unexpected(released.error());
auto fence = std::move(*released);
```

Every copied span/view expires with its underlying owner. Releasing an ordinary
borrow while another owner represents the same obligation is invalid. Views do
not implement weak-reference tracking or make stale aliases safe.

## Review and evidence limits

The focused tests cover NDK-shaped reference counts, real host fence descriptors,
view copies, owning copies/moves, reentrant copy assignment, partial allocation,
null native results, failure cleanup, checked image bounds, unknown status and
format/usage preservation, and a functional backend with independent values,
runtime factories, a two-field buffer identity and no redundant view aliases.
Compile-time rejection covers missing operations/types, wrong exact result/field
types, throwing operations, nontrivial views, raw integers, and raw enums.

GraphicsBridge's existing private Canvas renderer is migrated to typed native
operations and checks its own native pitch before forming a span. Its rendering
policy, callbacks, and Canvas interface remain a separate architectural issue;
this HardwareBuffer component does not certify that code. The old core hardware
value mirrors are removed rather than retained as a second canonical vocabulary.

Host fixtures and NDK syntax compilation do not prove compatibility with a
physical allocator or GPU. The standalone `//:hardware_buffers_example` clears
one buffer; it does not display a window, supply a swapchain, or complete an SDL3
port. Android builds run in GitHub CI; no emulator tests are added.
