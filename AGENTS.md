# Project instructions

## Language and architecture

- Write all new or substantially changed project-owned SDK, application, and
  native backend code in modern, idiomatic **C++23**. Follow
  [docs/CODE_STANDARDS.md](docs/CODE_STANDARDS.md).
- **Every new project-owned function is `noexcept`; `throw` is prohibited.**
  Use **`std::expected<T, Error>`** for recoverable failures and
  **`std::terminate()`** for unrecoverable failures. Use a fallible factory when
  construction can fail. `try`/`catch` is restricted to calls into third-party
  libraries whose exceptions we deliberately intend to recover from. Otherwise
  let an unexpected dependency exception reach the `noexcept` boundary and
  terminate; do not add a catch-all conversion layer. Whether a dependency
  failure should be recovered from requires human review, not a checker.
  Do not turn an ordinary recoverable failure into termination merely by adding
  `noexcept`. Migrate old code incrementally as it is touched; a repository-wide
  conversion is not a prerequisite for unrelated progress. Third-party sources
  and generated bindings retain their upstream conventions.
- Define optional C++ policy checks only with **clang-tidy**. Do not add a
  parallel checker, AST framework, or dependency solely for these checks.
  Checker work must not block product work; the rule applies even when a check
  is unavailable or cannot enforce a particular part of the policy.
- Keep generic frontend APIs in `include/javaless/{app,content,graphics,os,view}/`
  and shared implementation in `src/sdk/` or visible template definitions. They
  consume neutral concepts, semantic types, and the selected provider alias;
  only the explicit configuration header includes a concrete backend. Generic
  frontend definitions must not name Android/JNI/DEX/LLVM types, transaction
  numbers, private interfaces, or device-specific Parcel layouts.
- The SDK has two logical layers: a shared frontend and backend implementations.
  Frontend APIs and common policy are independent of a platform implementation.
  Public NDK wrappers and the JNI reference backend are version-independent
  **backend code**. Private framework protocols, discovery, and adaptation are
  Android-version-specific backend code. Implement Android 17 only for now;
  later versions must reuse the frontend through the same documented concepts.
- Public frontend types use `template<backend::Backend T = DefaultBackend>`.
  Select the single provider composition for an executable/library through
  `using DefaultBackend = ...` in its shared configuration. `T` means that same
  composition throughout the API, including resource facades. The aggregate
  `backend::Backend` concept checks every provided component; a `void` component
  is explicitly unsupported. Each frontend also requires the component it uses.
  Name component concepts `backend::Context`, `backend::HardwareBuffer`,
  `backend::Parcel`, and so on; place implementations in their own namespaces.
  Use compile-time dispatch and inline forwarding, not a runtime backend
  selector, virtual backend interface, or function table.
- Frontend and backend domain types, including errors, must be distinct. Share
  neutral semantic definitions and derive corresponding values with templates,
  `constexpr`, or `consteval`; do not assign fixed numeric error identities.
  Verify semantic correspondence before a direct cast. Keep unavoidable
  conversions small and inline, move diagnostics, and never expose a backend
  type in a frontend public signature. Keep integration glue at an explicit
  boundary instead of making either layer depend on the other's domain types.
- Represent API codes with closed, domain-specific classes and named
  **`static constexpr` `noexcept` factories**, not public enums. Keep construction
  and representation private, expose equality, and provide no integer constructor
  or conversion. Annotate code values with `[[clang::trivial_abi]]`. Internal
  discriminants have no fixed numeric ABI; mappings must preserve named meaning.
- Aim for **zero-cost abstractions**: callers should not pay for unused
  features, and a useful abstraction should compile to the equivalent direct
  operation where practical. Prefer value types, RAII, views and compile-time
  composition. Avoid hidden allocation, copies, type erasure and dynamic
  dispatch; justify necessary runtime costs, especially on hot paths. Do not
  replace clear code with elaborate templates merely to claim zero cost.
- Shape SDK responsibilities and operations roughly after Android's Java APIs,
  using idiomatic C++ ownership and value types. Recoverable API failures use
  `std::expected<T, E>`; when an operation has several distinct error types,
  use `std::variant<...>` as `E`. Do not collapse typed failures into exceptions
  or a universal string-only error.
- Keep the SDK primarily a C++ wrapper around Android facilities. Reuse the
  platform implementation when exposing its operation; do not add homemade
  replacements such as a software `Canvas`. Rendering algorithms belong in the
  application or rendering library. A future Canvas API must call the platform
  implementation through an explicit backend.
- Require Clang and use `[[clang::trivial_abi]]` and
  `[[clang::always_inline]]` directly, without compiler portability macros.
  Apply forced inlining to small header-visible forwarding and mapping paths;
  keep substantial IPC/compiler operations as normal leaves.
- Use `ref<T>` consistently for borrowed SDK objects. Ordinary data-owning
  objects use reference storage; audited single-native-identity owners use a
  non-owning union facade without retain/release, allocation, or an extra
  pointer indirection. A nested frontend/backend resource owner must preserve
  this property through both layers. Use effective `[[clang::trivial_abi]]`
  annotations and verify the generated ABI; size assertions alone are not proof.
  A borrowed facade must not release, move out, or take ownership of its resource.
- Use domain owners directly and destroy their single resource in the destructor
  when that is simplest. Do not add redundant `Handle` aliases or wrapper layers.
  Stable NDK adapters belong to the shared backend, outside Android-version
  directories. Prefer them whenever an existing usable native API supplies the
  operation. Parcel reading/writing uses the NDK implementation; do not restore
  a parallel handwritten in-memory Parcel reader or an owned libbinder adapter.
- Isolate Android-version-specific code under `src/platform/android17/`,
  including bootstrap discovery, private Binder adapters, wire formats, AIDL
  snapshots, input transport, private ABI assumptions, and source locks.
- The full SDL3 port contract is [docs/SDL3_PORT.md](docs/SDL3_PORT.md). A demo
  window or a list of interfaces does not satisfy that scope. Report unsupported
  operations honestly; do not implement success-returning service stubs.
- Preserve the pre-exec/post-exec boundary: AOSP DEX parsing, LLVM, and LLD run in bootstrap;
  the replacement process uses generated native code and C++/platform APIs.
  Do not add a JVM, DEX interpreter, compiler runtime, or other VM after exec.
- The vendored Binder/libutils/libbase port is a reusable standalone library,
  including its optional RPC/TLS and service targets. This app may link it only
  in bootstrap and host tests. The post-exec SDK aims to need only project code,
  libc++, and Android system/NDK services: no bundled or statically absorbed
  third-party libraries. Generated reader DSOs call the platform NDK Binder API.
  Keep existing private OS graphics dependencies explicit and version-isolated;
  never confuse them with vendored objects or claim they are public NDK APIs.

## Dependencies and builds

- Use the selected AOSP `libdexfile` sources in `third_party/aosp_dex/` for DEX
  parsing, verification, and typed Dalvik instruction decoding. Do not restore
  a parallel handwritten bytecode parser or a LIEF dependency. Preserve the
  upstream revisions, licenses, selected-file hashes, and documented adaptations.
  Keep project-specific Parcel analysis and lowering separate from this code.
  Use LLVM for native code generation and embedded LLD's
  ELF driver for linking generated readers. Load their sealed, inherited memfds
  with `android_dlopen_ext` and `ANDROID_DLEXT_USE_LIBRARY_FD`; never retain a
  bootstrap pointer or rebuild an executable image after exec. Keep Android
  LLVM sources pinned through the Bazel Central Registry. The selected AOSP
  files and LLVM/LLD build through native Bazel C++ rules as APK dependencies.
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
- **Never push directly to `main`.** Every change to `main` must go through a
  pull request. Keep PRs focused and reviewable, with clear titles and descriptions
  explaining the problem, resulting behavior, dependencies, and actual validation.
- **Push progress frequently.** Commit and push useful checkpoints after a
  coherent increment and before long builds, handoffs, or pauses. Do not leave
  substantial work only in a local worktree while waiting for the entire
  feature or its validation to finish.
- Work that is not ready for `main` belongs on a separate remote feature or
  `wip/<topic>-<agent>` branch. Clearly identify incomplete work and its actual
  validation status in the commit message or handoff. A checkpoint preserves
  progress; it does not certify build success or readiness to merge.
- **Subagents may commit and push their own assigned remote branches** using
  the existing authorized HTTPS access, without another approval request. Give
  each agent a distinct branch and worktree, coordinate shared files, and report
  the branch and pushed commit to the coordinating agent. Do not push another
  agent's branch or integrate into `main` without coordination.
- Review the staged paths before checkpointing; exclude generated build outputs,
  caches, and unrelated files. Preserve authorized source fixtures and provenance.
  Use ordinary fast-forward pushes; do not reset, clean, rewrite shared history,
  or force-push to make a checkpoint succeed. Integrate into `main` through a
  pull request after the relevant review and validation, independently of the
  checkpoint schedule.
- Provide the exact pushed commit when reporting source changes. Identify an APK
  by its actual source revision, ABI, checksum, and validation status. Never
  substitute an older prebuilt APK for a requested new build.
