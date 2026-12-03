# Directory and namespace layout

Public include paths start at `core/`, `backend/`, or `sdk/`. C++ namespaces mirror
those layers; there is no `javaless/` include prefix or `jl` namespace. This is the
canonical layout for new and moved project code. It supersedes the former shared
component folders and the prohibition on a public `ndk/` directory.

Group APIs by the corresponding Android Java subsystem. Parcel and Bundle belong
to `os`, Audio to `media`, and HardwareBuffer to `hardware`. Canvas remains in
`graphics`; activity, context, and window APIs belong to `app`, `content`, and
`view`. A component's public headers, implementation, and contract use the same
subsystem even when their responsibilities differ.

## Public headers

| Path | Namespace | Responsibility |
| --- | --- | --- |
| `include/core/*.hpp` | `core`, `core::semantic` | Neutral ownership, results, and reusable value storage |
| `include/backend/contracts/<subsystem>/*.hpp` | `backend::contracts::<subsystem>` | Portable component and value contracts |
| `include/backend/contracts/value_types.hpp` | `backend::contracts` | Shared code/error constraints |
| `include/backend/contracts/backend.hpp` | `backend::contracts` | Aggregate provider validity |
| `include/backend/<backend>/<subsystem>/*.hpp` | `backend::<backend>::<subsystem>` | Concrete backend component declarations |
| `include/backend/<backend>/<backend>.h` | `backend::<backend>` | Named type-level composition of implemented components |
| `include/backend/selected.hpp` | Configuration declares `backend::DefaultBackend` | One selection boundary per artifact |
| `include/sdk/<subsystem>/*.hpp` | `sdk::<subsystem>` | Frontend configuration, policy, and public operations |

Use `.hpp` for project C++ headers. The named composition files use `.h`, such as
`backend/ndk/ndk.h` and `backend/android17/android17.h`. Imported upstream files
and generated AIDL bindings keep their existing naming conventions. Project-owned
generators emit the corresponding backend namespaces. Do not add compatibility
forwarders in the retired public roots.

`core::owned<T>` and `core::Reference<T>` express ownership and reference views.
Legacy `core::Error`/`Result`/`Status` remain distinct from the reusable factory
values under `core::semantic`; moving them does not merge their representations.
The neutral Bundle snapshot and Parcel error values also live under `include/core/`.
Core depends on neither SDK implementations nor concrete backend headers.

Audio-specific concepts retain their nested scope,
`backend::contracts::media::Audio`. Each concrete component owns its categorical
types, such as `backend::ndk::media::Audio::Format`; frontends use the selected
component's exact types. Directory changes do not introduce a second vocabulary.

## Backend compositions and selection

The implemented backend identifiers are `ndk` and `android17`. `jni` names the
separate JNI backend option, whose current adapter remains a test-only legacy
fixture; there is no production `JniBackend` composition.

| Composition | Header | Supplied components |
| --- | --- | --- |
| `backend::ndk::NdkBackend` | `<backend/ndk/ndk.h>` | HardwareBuffer, Audio, Parcel, Codec |
| `backend::android17::Android17Backend` | `<backend/android17/android17.h>` | Those NDK components, plus Bundle and its Android 17 Parcel codec association |

Compositions are simple provider structs with aliases for real implementations.
They do not create runtime objects or virtual dispatch tables. The current
Android17 and JNI Context/Window adapters use the older virtual frontend API;
neither is advertised as a typed Context provider. A narrow provider may supply
one component. `backend::contracts::Backend` accepts a valid Context,
HardwareBuffer, Parcel, or Audio component, and each frontend additionally checks
its own component contract.

The artifact's configuration header selects one composition:

```cpp
#pragma once
#include <backend/android17/android17.h>

namespace backend {
using DefaultBackend = android17::Android17Backend;
}
```

Point `JAVALESS_BACKEND_CONFIG` at that header. `backend/selected.hpp` is the only
frontend boundary that includes the configuration; all translation units in an
artifact must use the same selection. A stable-only artifact may select
`ndk::NdkBackend` instead. Ordinary SDK consumers include headers such as
`<sdk/os/parcel.hpp>` and `<sdk/media/audio.hpp>`.

The stable generated-code ABI lives at `<sdk/os/codec_abi.h>`. Its C exports wrap
the selected C++ frontend; native Parcel mechanics live in the NDK Codec
component. Compile the ABI implementation with the consuming artifact's same
selection. See [CODEC.md](CODEC.md) for the explicit concepts, opaque resource
handles and lifetime rules.

## Implementation sources

Shared frontend sources use `src/sdk/<subsystem>/` and `sdk::<subsystem>`.
Concrete sources use `src/backend/<backend>/<subsystem>/` and the corresponding
backend namespace. Stable native wrappers live under `src/backend/ndk/`.
Android17 private implementation declarations use
`backend::android17::<subsystem>::detail`, with narrower private namespaces where
needed.

Android17 groups process roles inside the subsystem: `app/bootstrap/` and
`app/runtime/` hold entry and lifecycle work; `os/bootstrap/` holds discovery and
compilation; `os/handoff/`, `os/parcel/`, and `os/protocol/` hold their private
representations. Runtime window/input and graphics adaptation use `view/runtime/`
and `graphics/runtime/`. Private includes name their full path relative to
`src/`, for example `backend/android17/os/parcel/parcel_wire.hpp`.

`src/backend/common/os/parcel_arrays.cpp` holds version-independent operation
composition. `common` is shared support, not a selectable backend. Its current
definitions belong to the concrete `backend::ndk::os::Parcel` implementation.
Protocol layouts and discovery assumptions remain under Android17.

Version-independent compiler metadata, verified DEX catalog/decoding and bounded
record dataflow analysis live under `src/backend/common/os/bootstrap/` in
`backend::common::os::detail`. Their versioned targets declare platform identity,
entry methods, argument slots and native primitive equivalences explicitly;
Android 17's target stays under its `os/bootstrap/parcel/` directory. These are
pre-exec compiler facilities, not SDK frontends or post-exec runtime helpers.
The target seam and its evidence limits are specified in
[DEX_CODEC_BINDING.md](DEX_CODEC_BINDING.md).

Portable contracts and SDK headers cannot directly include concrete backends or
native APIs outside the selection boundary. NDK wrappers cannot import private
Android17 definitions. Bootstrap/compiler and post-exec dependencies remain
separate even when they share a subsystem. The linked-artifact audits, not the
directory names alone, enforce the runtime dependency limit.

## Dependency facades and retained evidence

Project-owned dependency facades use `<aosp_dex/memory_loader.hpp>` in namespace
`aosp_dex` and `<aosp_binder/android17/kernel_service_manager.hpp>` in namespace
`aosp_binder::android17`. This reorganizes the existing adapters without rewriting
upstream AOSP declarations or changing their licensing and source locks.

Preserve upstream snapshots, generated conventions, framework fixtures, and
archived evidence bytes. `VALIDATION.md` identifies historical artifacts and is
not rewritten to imply that a renamed source tree was tested on a device. Layout
changes also do not certify legacy code as fully modernized. Apply the existing
[code standards](CODE_STANDARDS.md) incrementally as code is touched.
