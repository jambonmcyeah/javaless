# Bootstrap compiler dependencies

The pre-exec bootstrap uses [LIEF](https://github.com/lief-project/LIEF) to parse
the device's DEX files. [lief.lock.json](lief.lock.json) pins release **1.0.0** to
commit `d05b3499b6934137e917c009a4df0a9dc8cb11c5` and records the hashes of its five
bundled dependency archives. The app does not contain a second DEX container
parser. Android's `java.util.zip.ZipFile`, called through JNI before `execve`,
provides the bytes of each `classes*.dex` entry to LIEF.

## Bazel builds

Both native dependencies are part of the APK's Bazel dependency graph. A normal
build needs an installed Android SDK/NDK, system LLVM 17 development files, host
CMake, Ninja, Python, and a C++23 compiler with `std::expected`. Configure the
Android tools, then ask Bazel to build the APKs:

```sh
python3 tools/configure.py --sdk /path/to/sdk --ndk /path/to/ndk --abi arm64-v8a
bazel build --config=android_arm64 //:apks
bazel test //:host_tests
```

Host tests have no Android SDK dependency. `//:lief_host` is the pinned native
host LIEF installation; `//:llvm_host` exposes the installed system LLVM 17
headers, shared libraries, `llvm-config`, and `llvm-tblgen`. Set
`EXECAPP_LLVM_CONFIG` to select a nonstandard installation; otherwise the
repository finds `llvm-config-17` on PATH. The actual tool versions and file
hashes are recorded as declared inputs. No host LLVM source build runs.

`//:lief_android` and `//:llvm_android` are the selected Android ABI's static
installations. Android LLVM uses the system host TableGen. The host patch
release may differ from the pinned Android source; provenance records both
versions separately, and `llvm-config` and TableGen must agree on LLVM 17.

LIEF uses `rules_foreign_cc`'s CMake rule. Its repository rule downloads the pinned
official source archive, verifies the archive and complete source-tree hashes,
and exposes every source file as a Bazel input. The five bundled dependency ZIPs
are passed to CMake as local inputs, so the compile action needs no network.
Pinned CMake and Ninja toolchains are selected through Bzlmod. A small following
action adds the source/ABI/API/NDK and installed-file checksums to `lief-build.json`.

LLVM comes from BCR `llvm-project` **17.0.4.bcr.1**, containing LLVM **17.0.4**.
`llvm_source.bzl` exposes the resolved BCR tree's `llvm/`, `cmake/` and
`third-party/` inputs without nested Bazel package boundaries. It does not fetch
a second LLVM checkout. Declared Bazel actions run CMake on those inputs and
publish installed Android static libraries, headers, and `llvm-build.json`.
Temporary CMake object trees are discarded. LLVM source resolution is recorded
in `MODULE.bazel.lock`; `llvm.lock.json` records the selected source and components.
The Android dependency build explicitly disables debug information and checks
the effective compiler flags, preventing the NDK's default `-g` from inflating
the cached archives.

All dependency compilation is upstream of the final APK action. Bazel's disk
cache can reuse these install-tree action outputs, and its repository cache can
reuse source downloads. The CI cache configuration is documented in
[.github/CI.md](../.github/CI.md). A changed source, lock, target ABI, native API or
NDK invalidates the relevant build. The native dependency adapter verifies the
manifests and every installed library/header checksum before making the
installations available to Bazel's C++ compile and link actions. Its linker
response file is a declared output; the complete installation trees remain
declared inputs.

For an advanced direct Python build, `build_apk.py` accepts explicit
`--lief-prefix` and `--llvm-prefix` directories produced by these targets. That
manual mode is not the normal Bazel or CI flow. `tools/build_lief.py prepare` and
`build` remain standalone development utilities; they are not CI preparation
steps and are not dependencies of `//:apks`.

## LLVM configuration

The bootstrap links LLVM Core, Object, MC, code generation and the transitive
libraries of the current APK architecture's backend: AArch64 or X86. No Clang,
Rust frontend, WASM runtime or LLVM execution engine is built for the app.
Host tools come from system LLVM, independently of Android libraries. The Android target
triple and generated `LLVM_NATIVE_TARGET` macro match the chosen ABI; the
installation verifier rejects mismatches before the bootstrap link.

The backend emits a bounded native Parcel-reader entry point with indirect
calls to an app-owned helper table. The bootstrap validates it against real
framework Parcel writes before handing the machine code to the replacement
process. The post-exec executable excludes the compiler and portable layout IR
source files. Its actual full symbol table and dynamic dependencies are checked
for LLVM, LIEF, VM and IR-interpreter dependencies during the APK build.

## Linking and size

Only the DEX format module is enabled. ELF, PE, COFF, Mach-O, ART, OAT, VDEX,
runtime instrumentation, JSON, logging, language bindings and examples are
disabled. LIEF still compiles common support code and bundled libraries; final
linking removes unused sections. Frozen is disabled to keep the build small.

Use the installed include directory, which contains generated LIEF configuration
and dependency headers. Put `lib/libLIEF.a` after the bootstrap objects on the
link command. Project bootstrap code uses C++23, `-DLIEF_STATIC`, `-ffunction-sections` and
`-fdata-sections`; link with `-Wl,--gc-sections -Wl,--exclude-libs,ALL`. The static
library is position independent. The NDK build selects `c++_static`, matching the
app's static C++ runtime choice. LIEF's own core is compiled without exceptions;
this does not disable exceptions in the app.

Do not treat archive size as APK size: an archive contains object code and
symbols that the final bootstrap link may discard. Measure the resulting Android
ELF and APK for each ABI after integration.

## Parser contract

The pinned API provides DEX classes, fields, prototypes, indexed method and field
references, method bytecode and register counts. Its `DEX/instructions.hpp`
provides opcode formats and instruction/payload sizes. Serialization analysis
uses those APIs to interpret the relevant methods; LIEF does not supply a full
Dalvik control-flow analyzer.

- Reject input that fails `LIEF::DEX::is_dex`, and explicitly check
  `LIEF::DEX::version` before parsing. Release 1.0.0 supports DEX versions 035,
  037, 038 and 039. A non-null parse result alone does not establish that the
  version was supported. DEX 040/041 and compact DEX are not accepted.
- Preserve boot-class-path order. `File::classes()` includes external class
  references as well as definitions; the pinned parser leaves `Class::index()`
  equal to `UINT_MAX` for those external placeholders. They must not override a
  later actual definition.
- During lazy discovery, retaining a DEX for one required class activates only
  that class. Other classes in the retained image must still be looked up from
  the start of the boot class path so earlier definitions take precedence. The
  catalog reuses retained images when their path, entry name and bytes match.
- `Method::code_offset()` points to the first instruction, and
  `Method::code_info().nb_registers()` gives the register count. Incoming register
  words can be derived from the prototype and static flag: long/double take two
  words, other parameters take one, and an instance method has one receiver word.
- Instruction sizes from LIEF are in bytes. Check bounds before decoding operands
  or following branches, and treat unsupported constructs as a pre-exec failure.
- LIEF 1.0.0 does not expose exception ranges through its public DEX method API.
  An analyzer requiring those ranges needs an upstream API extension, not a
  parallel parser of private DEX headers.

Relevant upstream sources are the pinned
[DEX parser](https://github.com/lief-project/LIEF/tree/1.0.0/src/DEX),
[public DEX headers](https://github.com/lief-project/LIEF/tree/1.0.0/include/LIEF/DEX),
[build options](https://github.com/lief-project/LIEF/blob/1.0.0/cmake/LIEFOptions.cmake),
and [bundled dependencies](https://github.com/lief-project/LIEF/blob/1.0.0/cmake/LIEFDependencies.cmake).

## Notices

LIEF is Apache-2.0. The bundled support dependencies use Apache-2.0, MIT, CC0 and
Boost licenses; for Mbed TLS and TF-PSA-Crypto this project selects their
Apache-2.0 option. Their upstream license texts are preserved in `licenses/`.
LLVM uses Apache-2.0 with LLVM Exceptions, preserved in `licenses/LLVM.txt`.
Include `NOTICE` and these license texts when distributing APKs containing the
bootstrap compiler libraries.
The user-authorized Nothing and Pixel framework JAR fixtures are committed in
[`tests/frameworks`](../tests/frameworks/README.md) for compiler regression tests.
They are separate from the APK contents. Their manifest records exact hashes,
origins, and the limits of the evidence; host compilation does not establish
device runtime compatibility or redistribution terms for unrelated ROM files.
