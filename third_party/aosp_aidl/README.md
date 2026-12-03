# Selected AOSP AIDL frontend

`//third_party/aosp_aidl:frontend` builds the real AOSP AIDL lexer, GLR parser,
AST, name/import resolver, constant evaluator, annotations, diagnostics, and
validation routines. It is a Linux host tool dependency. It is not linked into
the APK or the process after `execve`.

## Source and adaptation

The source pin is Android 17's AIDL compiler commit
`9a94664f74536bf28010207fd1804b04c6435e2c` from
[platform/system/tools/aidl](https://android.googlesource.com/platform/system/tools/aidl/+/9a94664f74536bf28010207fd1804b04c6435e2c/).
`UPSTREAM.json` records each selected file's original and installed SHA-256,
exact source URL, byte count, and any local patch. The Apache-2.0 notice is
retained in full.

`patches/frontend-only.patch` removes output-generation dispatch and unrelated
API comparison/preprocessing entrypoints from `aidl.cpp`/`aidl.h`. It preserves
the bodies of `internals::load_and_validate_aidl`, filename/header/annotation
validation, and method-ID assignment. No parser or validation check is replaced
by a stub. Java, C++, NDK, Rust, and analyzer output generators are not imported
or linked. The small upstream CodeWriter utility remains because the AST and
I/O abstraction use its real formatting and virtual interfaces.

GNU Bison 3.8.2 and Flex 2.6.4 regenerate the selected `.yy`/`.ll` grammar as
declared Bazel actions. Their BCR rules also declare M4 and the Bison skeletons;
the build does not discover a parser executable from the host PATH. The
selected libbase headers use the shared Android support target plus its
host-only Result/fmt dependency. All exact BCR module revisions are in
`MODULE.bazel`.

## Public wrapper

Project code should depend on `//tools/aidl_frontend:frontend` and use its
`load_schema(inputs, include_roots)` function. The returned move-only Schema
owns the resolved upstream AST and exposes it read-only. The wrapper selects
AOSP's Java-language validation, which can represent declaration-only Java
Parcelables without inventing C++/NDK headers or field layouts. It does not
generate Java. Detailed source diagnostics retain the upstream stderr output;
ordinary invalid options and sources return `std::expected` errors.

The compiler source pin does not choose a device protocol version. Callers
choose a separately pinned, complete AIDL input/import tree for each Android
version. Structured AIDL definitions describe their fields; opaque Parcelable
declarations do not. A downstream emitter must preserve that distinction and
require a real external codec when the source has no field schema.

## Validation

`source_integrity_test` verifies the selected source and adaptation bytes.
`//tests/aidl_frontend:frontend_test` exercises real Android 16/17 import
closures and synthetic valid/invalid inputs against this library. The loader
serializes upstream global getopt/diagnostic state; a Schema's const AST may
then be consumed independently. Host parsing is not Android Binder or device
execution validation.

Pass one consistent path spelling for each include root and input. Upstream
path cleanup removes leading `./` but does not resolve symlink aliases or
canonicalize arbitrary absolute/relative mixtures; such aliases can produce
ordinary duplicate-definition or filename diagnostics.

Run the focused host gate with:

```sh
bazel test //tests/aidl_frontend:frontend_test
bazel run //tools/aidl_frontend:schema_inspect -- \
  -I tests/aidl/android17 -- \
  tests/aidl/android17/android/os/IServiceManager.aidl
```

The initial Linux Clang 21 validation built Bison/Flex/M4, generated the actual
parser/scanner, linked the frontend and inspection tool, and passed 56 AST
checks under Bazel. Those checks include shared imports across multiple root
inputs, schema move lifetime, invalid-input recovery, and the genuine Android
17-only nested record/method difference. Project-owned loader/CLI/test sources
also passed strict C++26 syntax checks; upstream sources retain their normal
GNU C++ conventions.
