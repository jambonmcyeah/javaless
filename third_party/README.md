# Bootstrap compiler dependencies

The bootstrap uses selected Android Open Source Project `libdexfile` sources
for DEX parsing and verification, ART's typed `Instruction` APIs for Dalvik
instruction decoding, LLVM for native code generation, and embedded LLD for
ELF linking. All three dependencies run before `execve`.

## Selected AOSP sources

[`aosp_dex/`](aosp_dex/README.md) contains a small, pinned source selection from
Android 17 r1. Its [manifest](aosp_dex/UPSTREAM.json) records the exact ART,
libbase, and JNI-header revisions, original file hashes, imported hashes, and
local adaptations. The package provides `DexFile`, `DexFileVerifier`,
`ClassAccessor`, code-item accessors, exception metadata, and `Instruction`
operand accessors and disassembly. It does not bring in the ART runtime or JVM.

The memory opener retains the input bytes, verifies structure and checksums,
and exposes all logical DEX041 entries. Bootstrap still uses Android's public
ZIP APIs through JNI to obtain `classes*.dex` bytes. Host corpus tests use
Python's ZIP reader. ZIP extraction is separate from DEX parsing.

Project code checks instruction and payload bounds before invoking ART's
accessors. The selected upstream decoder supplies formats, registers, literals,
reference indices, branches, and invoke arguments. Project code supplies the
Parcel-specific analysis and LLVM lowering; it does not duplicate those binary
instruction formats or claim to run ART's complete method verifier.

The catalog keeps boot-class-path precedence, activates only the requested
class during lazy discovery, and rejects a changed image at an existing archive
path. Owned memory remains alive for every AOSP view. Metadata and generated
native reader artifacts cross the bootstrap boundary; DEX objects do not.

## Native Bazel graph

The normal build uses a local Android SDK/NDK and matching installed LLVM/LLD 17
host development packages:

```sh
python3 tools/configure.py --sdk /path/to/sdk --ndk /path/to/ndk --abi arm64-v8a
bazel build --config=android_arm64 //:apks
bazel test //:host_tests //third_party/aosp_dex:memory_loader_test
```

`//third_party/aosp_dex:dexfile` is a native `cc_library`. `//:dex_host` and
`//:dex_android` forward its `CcInfo` and record the actual compiled archives,
selected source bytes, include paths, definitions, and link options. Host tests
consume Bazel's archive outputs and original header inputs through runfiles;
there is no installation tree or second third-party build inside the runner.

The Android bootstrap links these archives. The replacement executable has no
AOSP parser dependency. The APK audit inspects the actual unstripped runtime
for ART/DEX parser, LLVM, LLD, VM, and interpreter symbols and dynamic libraries.
The selected sources and LLVM/LLD are statically linked into the bootstrap;
public Android libraries remain ordinary platform dependencies.

## LLVM and LLD

The Android sources come from BCR `llvm-project` **17.0.4.bcr.1**, containing
LLVM **17.0.4**. The maintained `utils/bazel`-derived definitions are in
[`llvm_bazel/`](llvm_bazel/README.md). Their provenance distinguishes the exact
BCR redistribution baseline from a pristine upstream checkout.

Separate AArch64 and X86 source facades enable exactly one code generator each.
TableGen, source compilation, and archiving are independent Bazel actions.
The bootstrap links LLD ELF/Common and the transitive LLVM closure, including
LTO/Passes. No Clang frontend, WASM runtime, or execution engine is built for the
app. LLVM libraries use release optimization, no debug information, and no
exceptions or RTTI. Project C++23 code retains its own compilation policy.

`LlvmNativeProvenance` records the source pin, local overlay hashes, backend,
NDK revision, host tool identity, and hashes of the exact linked archives.
The bootstrap disables the optional object-list link expansion so those
recorded archive inputs match its actual linker command.

Host tests use installed LLVM/LLD 17 instead of rebuilding them. Set
`EXECAPP_LLVM_CONFIG` and, if necessary, `EXECAPP_LLD_PREFIX` to select the
installation. Its actual versions and inputs are recorded separately from the
Android source pin. TableGen and llvm-config must agree, and a linked LLD probe
checks its version. Other distro runtime libraries remain host execution-
platform dependencies; CI includes the runner image and host tools in cache
identity. No host LLVM or LLD source build runs.

## Generated readers and caches

LLVM emits a PIC object. Embedded LLD links it against the selected NDK Binder
stub into an ELF shared library importing public `AParcel` functions. Bootstrap
validates and seals the library, tests it against framework Parcel writes, and
passes that exact memfd through exec. Android loads it using
`ANDROID_DLEXT_USE_LIBRARY_FD`. No compiler or linker survives the boundary.

Bazel's action cache can retain each successful compile, generation, and archive
action independently. The repository cache retains verified source downloads.
The [CI guide](../.github/CI.md) documents `setup-bazel` cache namespaces and
artifact delivery. A cold build still needs to populate the new action graph;
old monolithic CMake objects cannot satisfy native Bazel compile actions.

## Notices and evidence limits

Selected AOSP files retain their upstream license headers, NOTICE files, and
recorded adaptations. Their combined notice is packaged as `AOSP.txt`. LLVM's
Apache-2.0 license with LLVM exceptions is packaged as `LLVM.txt`. Include the
project and third-party notices when distributing the APK.

The authorized Nothing and Pixel framework JARs in
[`tests/frameworks/`](../tests/frameworks/README.md) are compiler regression
inputs, not APK contents. Their manifest preserves exact hashes and origins.
Host parsing, native code generation, and ELF loading do not establish Android
device behavior; the real writer oracle and live Binder path are device checks.
