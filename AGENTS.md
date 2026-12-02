# Project instructions

## Language and architecture

- Write all new or substantially changed project-owned SDK, application, and
  native backend code in modern, idiomatic **C++23**. Follow
  [docs/CODE_STANDARDS.md](docs/CODE_STANDARDS.md).
- Keep the portable public SDK in `include/javaless/` and its implementation in
  `src/sdk/`. Neither may depend on Android private interfaces, JNI, LIEF, LLVM,
  platform headers, transaction numbers, or device-specific Parcel layouts.
- Public C++ wrappers around stable NDK APIs belong in `include/javaless/ndk/`,
  with implementations in `src/platform/ndk/`. Prefer these wrappers whenever
  an existing usable NDK API supplies the required operation.
- Isolate Android-version-specific code under `src/platform/android17/`,
  including bootstrap discovery, private Binder adapters, wire formats, AIDL
  snapshots, input transport, private ABI assumptions, and source locks.
- The full SDL3 port contract is [docs/SDL3_PORT.md](docs/SDL3_PORT.md). A demo
  window or a list of interfaces does not satisfy that scope. Report unsupported
  operations honestly; do not implement success-returning service stubs.
- Preserve the pre-exec/post-exec boundary: LIEF, LLVM, and LLD may run in bootstrap;
  the replacement process uses generated native code and C++/platform APIs.
  Do not add a JVM, DEX interpreter, compiler runtime, or other VM after exec.

## Dependencies and builds

- Use LIEF for DEX parsing, LLVM for native code generation, and embedded LLD's
  ELF driver for linking generated readers. Load their sealed, inherited memfds
  with `android_dlopen_ext` and `ANDROID_DLEXT_USE_LIBRARY_FD`; never retain a
  bootstrap pointer or rebuild an executable image after exec. Keep Android
  LLVM sources pinned through the Bazel Central Registry and build LIEF using
  `rules_foreign_cc`. Their Android builds remain dependencies of the APK action.
  Build Android LLVM/LLD with the repository-owned definitions in
  `third_party/llvm_bazel/`, derived from upstream `utils/bazel`, so TableGen,
  compilation, and archiving are individual Bazel actions. Do not route the APK
  through a monolithic CMake LLVM build or rebuild the host LLVM tools.
- Use matching installed system LLVM and LLD for host builds and framework corpus tests.
  Record the detected version and actual inputs in build provenance and cache
  identities. Never label system binaries as the pinned Android source build.
- Host tests must retain native compiler coverage, including the user-authorized
  `framework.jar` fixtures in `tests/frameworks/`. Preserve exact bytes, hashes,
  provenance, and explicit evidence limits. Additional fixtures need a known
  origin; do not add entire ROM images or unrelated device data.
- Run focused tests for changes to ownership, decoding, lifecycle sequencing,
  code generation, and platform boundaries. State which checks ran and which
  device behaviors remain untested. Never claim host inspection proves Android
  runtime compatibility.
- Third-party sources and generated bindings retain upstream conventions. Host
  build scripts can use Python or shell; app/SDK implementations remain C++.

## Repository access and delivery

- **Do not use the GitHub connector.** Use the existing authorized Git HTTPS
  credentials for repository operations. Do not restart browser authentication
  or 2FA unless the user explicitly requests it.
- Keep credentials, tokens, signing keys, and personal device data out of
  commits and logs. Do not print credential helper contents. The authorized
  framework corpus is a deliberate repository test input.
- Provide the exact pushed commit when reporting source changes. Identify an APK
  by its actual source revision, ABI, checksum, and validation status. Never
  substitute an older prebuilt APK for a requested new build.
