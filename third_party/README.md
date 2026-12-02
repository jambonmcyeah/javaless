# Bootstrap compiler dependencies

The pre-exec bootstrap uses [LIEF](https://github.com/lief-project/LIEF) to parse
the device's DEX files. [lief.lock.json](lief.lock.json) pins release **1.0.0** to
commit `d05b3499b6934137e917c009a4df0a9dc8cb11c5` and records the hashes of its five
bundled dependency archives. The app does not contain a second DEX container
parser. Android's `java.util.zip.ZipFile`, called through JNI before `execve`,
provides the bytes of each `classes*.dex` entry to LIEF.

## Bazel builds

Both native dependencies are part of the APK's Bazel dependency graph. A normal
build needs an installed Android SDK/NDK, matching system LLVM/LLD 17 development files, host
CMake, Ninja, Python, and a C++23 compiler with `std::expected`. Configure the
Android tools, then ask Bazel to build the APKs:

```sh
python3 tools/configure.py --sdk /path/to/sdk --ndk /path/to/ndk --abi arm64-v8a
bazel build --config=android_arm64 //:apks
bazel test //:host_tests
```

Host tests have no Android SDK dependency. `//:lief_host` is the pinned native
host LIEF installation; `//:llvm_host` exposes the installed system LLVM 17
headers, LLVM shared libraries, LLD ELF/Common static archives, `llvm-config`,
and `llvm-tblgen`. Set
`EXECAPP_LLVM_CONFIG` to select a nonstandard installation; otherwise the
repository finds `llvm-config-17` on PATH. `EXECAPP_LLD_PREFIX` can select a
separate matching LLD installation. The actual tool versions and file hashes
are recorded as declared inputs, and a linked consumer verifies LLD's version.
No host LLVM or LLD source build runs.

TableGen's binary, declared LLVM libraries, and installation identity are build
inputs. Its other distro runtime libraries are provided by the host execution
platform; CI records that platform in its cache namespace.

`//:lief_android` is the selected Android ABI's foreign_cc installation.
`//:llvm_android` exposes ordinary native Bazel LLVM/LLD targets and their build
provenance; it does not construct an installation directory. Android LLVM uses
the system host TableGen. The host patch
release may differ from the pinned Android source; provenance records both
versions separately, and `llvm-config` and TableGen must agree on LLVM 17.

LIEF uses `rules_foreign_cc`'s CMake rule. Its repository rule downloads the pinned
official source archive, verifies the archive and complete source-tree hashes,
and exposes every source file as a Bazel input. The five bundled dependency ZIPs
are passed to CMake as local inputs, so the compile action needs no network.
Pinned CMake and Ninja toolchains are selected through Bzlmod. A small following
action adds the source/ABI/API/NDK and installed-file checksums to `lief-build.json`.

LLVM comes from BCR `llvm-project` **17.0.4.bcr.1**, containing LLVM **17.0.4**.
We maintain its upstream `utils/bazel`-derived build definitions in
[`llvm_bazel/`](llvm_bazel/), including exact import provenance and license.
The pinned redistribution already applies that overlay; our import preserves
that distinction and the baseline hashes instead of claiming a pristine
upstream checkout. Android settings and host TableGen integration are maintained
in these checked-in build files.

`llvm_source.bzl` combines the same BCR C++ sources with our local build
definitions in separate AArch64 and X86 repositories. Each enables only its
selected backend. Native Bazel actions perform TableGen generation, compile
individual source files, and archive each library. LLD ELF/Common and their
LLVM dependencies supply ordinary `CcInfo`; no CMake build or install action
sits between them and the APK. The LLVM-specific compile policy disables debug
information after the NDK defaults, including for X86 assembly inputs.

`LlvmNativeProvenance` records the source pin, checked-in overlay hashes,
selected backend, actual NDK revision, host TableGen identity, and hashes of
the archives supplied to the link. It only records already built artifacts.

All dependency compilation is upstream of the final APK action. Bazel's disk
cache can reuse individual LLVM compile/generation outputs and LIEF's
installation outputs; its repository cache reuses source downloads.
The CI cache configuration is documented in
[.github/CI.md](../.github/CI.md). A changed source, lock, target ABI, native API or
NDK changes the corresponding Bazel action keys. LIEF's adapter verifies the
manifest and installed library/header checksums before exposing its declared
linker response file. LLVM retains Bazel's native header and library dependency
graph throughout. Existing standalone install-tree utilities are outside the
APK/CI graph; the commands above are the supported integrated build path.

## LLVM configuration

The bootstrap links LLD's ELF/Common driver libraries, LLVM Core, Object, MC,
code generation, and the complete transitive static dependency closure,
including LTO/Passes and the current APK architecture's backend: AArch64 or X86. No Clang,
Rust frontend, WASM runtime or LLVM execution engine is built for the app.
Host tools come from system LLVM, independently of Android libraries. The Android
toolchain, target triple, and generated `LLVM_NATIVE_TARGET` macro select the same
ABI. The provenance action rejects a source/backend/toolchain mismatch before
the APK can be packaged.

The backend emits a bounded native Parcel-reader entry point with direct NDK
scalar reads and indirect compound operations through a helper table. Embedded
LLD links the result against the selected NDK Binder stub into a real ELF shared
library. Bootstrap seals and loads that library, validates it against framework
Parcel writes, and hands its exact descriptor to the replacement process.
The post-exec executable excludes the compiler, linker, and portable layout IR
source files. Its actual full symbol table and dynamic dependencies are checked
for LLVM, LLD, LIEF, VM and IR-interpreter dependencies during the APK build.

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
