# Selected AOSP DEX sources

This package supplies the DEX file access, verification, typed Dalvik instruction
decoding, and disassembly used by the Android 17 bootstrap. It imports selected
files from AOSP's `art/libdexfile`, the headers they actually use from
`art/libartbase`, and the JNI type declarations. Shared string/logging support
comes from `//third_party/android_support:android_base_support`; DEX and Binder
link the same definitions once. This package does not build the ART runtime or
the complete upstream libraries.

The source tag is **android-17.0.0_r1**. Exact revisions are:

| Project | Commit | Selected purpose |
| --- | --- | --- |
| [platform/art](https://android.googlesource.com/platform/art/+/b753cf97923c3695338d21466fa14c57b480a59a/) | `b753cf97923c3695338d21466fa14c57b480a59a` | DEX file, verifier, instruction, accessor and support sources |
| [platform/system/libbase](https://android.googlesource.com/platform/system/libbase/+/fef4173e19d97cd4b4fc09a06bccbf800d0d3937/) | `fef4173e19d97cd4b4fc09a06bccbf800d0d3937` | String utilities, logging interface and support headers |
| [platform/libnativehelper](https://android.googlesource.com/platform/libnativehelper/+/5b63a7e308ca88c5c4a2a74dfda9c73ed17cfebb/) | `5b63a7e308ca88c5c4a2a74dfda9c73ed17cfebb` | `jni.h` type declarations; no JVM or JNI implementation |

`UPSTREAM.json` records every imported file's exact URL, original SHA-256 and
checked-in SHA-256. Local changes have reviewable patches under `patches/`.
Original copyright notices and the projects' complete NOTICE files are retained
under `upstream/`. The shared libbase file hashes and NOTICE are maintained in
`third_party/android_support/`; the dependency and revision are identified in
this package's manifest. Selected source files carry Apache-2.0 notices.

## API and build

Depend on `//third_party/aosp_dex:dexfile`. Public include paths are exported by
`build_config.bzl` and the shared support dependency; the library uses C++23
with upstream GNU extensions. It links the platform's zlib. Shared support
supplies the stable NDK `liblog` dependency on Android. The `source_files`
filegroup exposes all DEX and shared-support inputs for build provenance. The upstream `generate_operator_out.py` script runs
as a declared Bazel action to generate the selected enum diagnostic functions.

`aosp_dex::open_memory` in `<aosp_dex/memory_loader.hpp>` accepts a shared,
immutable byte vector and returns every logical DEX in that container. Each
returned `art::DexFile` retains the byte owner. It supports upstream standard
DEX versions 035, 037, 038, 039, 040 and 041, including multiple logical DEX files
in a 041 container. Compact DEX and ZIP input are outside this entry point. The
application already extracts the `classes*.dex` entries before calling it.

The catalog uses the same interfaces as AOSP's
[dexdump](https://android.googlesource.com/platform/art/+/b753cf97923c3695338d21466fa14c57b480a59a/dexdump/dexdump.cc):
`DexFile`, `ClassAccessor`, `CodeItemDataAccessor` and `CatchHandlerIterator`.
`art::Instruction` supplies the opcode, format, width, typed registers,
immediates, indexes, branch operands and `DumpString` disassembly. The project
keeps its Parcel semantic analysis and native code generation.

## Verification boundary

The memory entry point always calls ART's `DexFile::Init` and `dex::Verify` with
checksum verification enabled. It checks the physical header/container envelope
before ART constructs a view, and returns an error without exposing partially
opened files. Failed upstream `CHECK`s remain fatal and diagnostics remain real.

The supplied buffer must contain exactly one complete image. Ordinary DEX must
start at offset zero and declare the complete buffer size. Every DEX041 header
must declare the same complete physical container, including following entries.
Trailing bytes, shortened container declarations that hide later entries, and
legacy DEX headers inside a DEX041 container are rejected. This is stricter than
ART's general mapping API, which also permits a DEX view within a larger mapping.

`DexFileVerifier` validates file structure and references. It does **not** replace
ART's runtime method verifier, nor does it make every unchecked instruction
accessor safe on arbitrary bytecode. The project performs a bounded instruction
and payload walk before using the typed operand accessors. Full ART method
verification, class linking and execution are not included.

The DEX implementation belongs to bootstrap and host tests. It is not linked
into the replacement process after `execve`. The shared libbase target may also
be used independently by the native Binder runtime; that dependency does not
pull DEX parsing into the runtime.

## Local adaptations

1. `adapters/memory_dex_file_loader.cpp` selects the construction/verification
   logic from upstream `DexFileLoader::OpenCommon` and the non-ZIP container loop
   from `DexFileLoader::Open`. It adds explicit ownership, checked container
   envelopes, exact whole-image framing and `std::expected` errors. File descriptors, ZIP extraction,
   mapping, OAT files and compatibility overloads are omitted.
2. `dex_file.cc` drops an unused include of the complete loader interface.
3. `base/macros.h` drops the unused `ART_FORMAT` macro and its fmt include.
   None of the selected sources uses that formatter; no substitute is defined.
4. `DexFileVerifier::CheckInterSection` only forms a string-ID pointer when the
   section is nonempty. Upstream otherwise asserts on offset zero for an empty
   string section in a later DEX041 container entry. The verification loop and
   debug checks remain intact.
5. The project Bazel adapter exposes upstream headers as system includes while
   keeping its own public adapter header under ordinary project diagnostics.
   Consumers can retain strict C++26 warnings without modifying upstream code.

`//third_party/aosp_dex:memory_loader_test` checks all six standard versions,
multi-entry 041 ownership/bounds, complete image framing, malformed input rejection, checksum and map
verification, and an actual typed instruction/disassembly result. These host
checks do not establish Android device behavior.
