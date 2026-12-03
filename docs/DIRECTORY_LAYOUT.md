# Directory ownership

Organize project code by **layer, then component**. A component keeps its related
headers and implementation files together. Public frontend domains keep their
Android-like names; backend components use the operation they supply, such as
`parcel`, `hardware_buffer`, or `audio`.

| Directory | What belongs here |
| --- | --- |
| `include/javaless/core/` | Neutral values, ownership, results, and shared semantic concepts |
| `include/javaless/{app,content,graphics,media,os,view}/` | Public frontend APIs, configuration, defaults, and validation policy |
| `src/sdk/<domain>/` | Out-of-line implementations of those portable frontend APIs |
| `include/javaless/backend/<component>/` | Neutral contracts consumed by frontends and implemented by backends |
| `include/javaless/backend/` | Backend composition, selected configuration boundary, and contracts shared by several components |
| `include/javaless/backend/ndk/<component>/` | Public declarations of stable native backend implementations |
| `src/platform/ndk/<component>/` | Direct NDK calls, native ownership, and native status handling |
| `src/platform/common/<component>/` | Version-independent compositions of checked backend operations |
| `src/platform/android17/` | Android 17 private framework integration, with the phase/component divisions below |
| `tools/aidl/frontend/` | Host AIDL parsing and semantic validation through the pinned AOSP frontend |
| `tools/aidl/codegen/` | Owning normalized AIDL model and subsequent host code generation |
| `tools/` and `build_defs/` | Repository tooling and Bazel rules |
| `tests/{core,audio,hardware_buffer,parcel}/` | Portable and stable native component tests |
| `tests/android17/<component>/` | Tests and C++ fixtures for version-specific components |
| `tests/aidl/{frontend,codegen}/` | AIDL stage tests and their Bazel packages |
| `tests/backends/<provider>/` | Explicit test compositions and the test-only JNI backend |
| `examples/<example>/` | Applications using the public frontend and a selected provider |

The neutral Parcel contract is `backend/parcel/parcel.hpp`; its separate codec
contract is `backend/parcel/codec.hpp`. The stable native declaration is
`backend/ndk/parcel/parcel.hpp`. Its implementation is split according to the
operations it performs:

- `src/platform/ndk/parcel/parcel.cpp` and `parcel_arrays.cpp` call native APIs.
- `src/platform/common/parcel/parcel_arrays.cpp` composes the checked scalar
  wrapper operations. It does not call NDK C functions or embed versioned wire
  layouts.

Audio and hardware buffers follow the same component paths. Public C++
namespaces and type ownership are independent of these physical directories;
moving a file does not introduce type aliases or change the API's defining scope.

## Android 17 phases

| Directory | Responsibility |
| --- | --- |
| `bootstrap/dex/` | DEX catalog and typed instruction decoding |
| `bootstrap/framework/` | Installed framework snapshots and discovery |
| `bootstrap/parcel/` | Reader analysis and native Parcel code generation |
| `bootstrap/native/` | Native ELF linking and embedded link-stub declarations |
| `common/framework/` | Validated framework layouts and transaction-ID tables |
| `common/handoff/` | Sealed state passed across exec |
| `common/parcel/` | Reader ABI, Parcel helpers, and owned bootstrap sample readers |
| `runtime/{activity,binder,framework,graphics,input,parcel,window}/` | Post-exec private framework adapters, grouped by component |
| `parcel/` | Version-specific Parcel codecs that compose the stable native backend |
| `protocol/` | Pinned AIDL inputs, source snapshots, locks, and generated protocol conventions |

The bootstrap and runtime entry points remain at their phase roots. Shared
phase utilities, such as discovery progress and runtime logging, also remain
there. The Android 17 `common/` directory is still version-specific; a file's
build dependencies determine whether it may enter the post-exec process.
The separate `src/platform/common/` directory is version-independent.

## Includes, builds, and fixtures

Use explicit includes from the appropriate source root. For example:

```cpp
#include <javaless/backend/parcel/parcel.hpp>
#include <javaless/backend/ndk/audio/audio.hpp>
#include "bootstrap/dex/dex_catalog.hpp"
#include "common/parcel/parcel_wire.hpp"
```

The last two forms are private Android 17 includes. Only version-specific
targets receive `src/platform/android17` as an include root. Test fixtures use
their explicit `tests/...` paths. Do not add every component directory to the
include search path to make unqualified names resolve. Project-owned C++
headers use `.hpp`; upstream sources, controlled C API declarations, and
generated files retain their required conventions.

The root `BUILD.bazel` declares SDK and platform components and their dependency
boundaries. AIDL tools and stage tests have their own packages. Keep source
lists, globs, action inputs, runfiles, test runners, and CI labels in sync when
moving files. `tools/check_sdk_boundaries.py` scans component subdirectories and
guards the portable, common platform, native, and version-specific boundaries.

Pinned fixtures keep their source layouts: `third_party/`,
`src/platform/android17/protocol/`, `tests/aidl/{android16,android17,fixtures}/`,
`tests/ndk_host/`, and `tests/frameworks/`. Their locks, licenses, and upstream
identities are not reorganized with project code. `tests/ndk_stub/` holds shared
host C API fakes; the audio-specific fixture lives in `tests/audio/stub/`.
Historical evidence under `evidence/` and recorded logs retain the paths used
by the revision they describe.
