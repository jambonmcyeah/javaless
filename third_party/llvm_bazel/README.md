# Vendored LLVM and LLD Bazel definitions

The Android bootstrap builds LLVM and LLD as individual Bazel C++ targets. The
C++ sources still come from the checksum-pinned Bazel Central Registry
`llvm-project` module, version `17.0.4.bcr.1` (LLVM 17.0.4). This directory owns
the build definitions applied to those sources, so fixes are reviewable in this
repository and do not depend on editing a downloaded module cache.

## Origin and license

The baseline files were extracted from the exact
[BCR redistribution archive](https://github.com/bazel-contrib/llvm-project-redist/releases/download/llvmorg-17.0.4.bcr.1/llvm-project-17.0.4.bcr.1.bzl.tar.zst)
recorded in [UPSTREAM.json](UPSTREAM.json). That archive already applies the
LLVM Bazel overlay and modernizes its rule imports. It is derived from
[LLVM's upstream Bazel definitions](https://github.com/llvm/llvm-project/tree/llvmorg-17.0.4/utils/bazel/llvm-project-overlay);
the recorded baseline is the redistribution's bytes, not a claim that they are
identical to the unmodified upstream tag. The Apache 2.0 license with LLVM
exceptions is preserved in [LICENSE.txt](LICENSE.txt).

`UPSTREAM.json` records the archive SHA-256 and the original hash and byte count
of every imported file. Those baseline hashes stay unchanged when we adapt a
definition. The generated `source.json` records the hashes of the actual
applied definitions, the source lock, and the selected backend.

## Layout and local adaptations

`overlay/` mirrors paths in the LLVM source repository. BUILD files are stored
as `BUILD.bazel.in` so they do not create nested packages inside this repository;
the constructor installs them under their normal BUILD names. Other source
files are exposed through a facade with real directories and individual file
symlinks. Overlay replacements unlink the facade member before writing, leaving
the immutable BCR source cache unchanged.

The project adaptations currently provide:

- Android NDK platform definitions and native triples for API 37, with the
  shared LLVM/LLD policy disabling debug information, exceptions, and RTTI.
- Execution-platform TableGen from the declared, installed system LLVM 17
  package. The host TableGen binary, LLVM shared files, and system identity are
  declared. The distribution's libc, libstdc++, z3, zlib, zstd, and tinfo remain
  installed execution-platform dependencies. Android code generation does not
  build a second host LLVM from sources.
- Two source repositories, `execapp_llvm_aarch64` and `execapp_llvm_x86_64`, each
  with one generated `llvm/targets.bzl` entry. LLD's `AllTargets` dependencies
  therefore select only the corresponding backend.
- Embedded `//lld:ELF` and its `//lld:Common` dependency. Other upstream driver
  targets remain in the vendored file but are not selected by the bootstrap.

`build_defs/llvm_source.bzl` and `tools/overlay_llvm_source.py` construct the two
repositories. `build_defs/llvm_native.bzl` consumes their normal `CcInfo` and
records the actual native archive inputs; no installation tree or shell linker
expansion is needed for this path. Host compiler tests continue to use the
separately recorded, installed system LLVM and LLD versions.

These definitions describe build configuration. Successful analysis alone does
not establish that the resulting Android libraries compile, link, or run on a
device; those checks are reported separately.
