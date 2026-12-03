# Project instructions

## Language and architecture

- Write all new or substantially changed project-owned SDK, application, and
  native backend code in modern, idiomatic **C++26**, using Clang's `-std=c++2c`
  with the pinned toolchain. Check required language/library features explicitly;
  the mode alone does not guarantee complete C++26 support. Follow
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
- Follow [docs/DIRECTORY_LAYOUT.md](docs/DIRECTORY_LAYOUT.md) for the canonical
  directory and namespace layout. Public roots are `include/core/`,
  `include/backend/`, and `include/sdk/`, with no project-name prefix or `jl`
  namespace. Group contracts, implementations, and SDK frontends by Android Java
  subsystem: Parcel/Bundle in `os`, Audio in `media`, HardwareBuffer in
  `hardware`. Their namespaces are `backend::contracts::<subsystem>`,
  `backend::<backend>::<subsystem>`, and `sdk::<subsystem>`; neutral utilities
  use `core` and `core::semantic`.
- Shared frontend code in `include/sdk/` and `src/sdk/` depends only on neutral
  core values, backend contracts, and other frontend code. Only
  `backend/selected.hpp` may include the selected configuration. Frontends and
  contracts must not otherwise import concrete backends, native headers, JNI,
  compiler APIs, transaction numbers, or device wire layouts. Concrete backend
  headers live under `include/backend/<backend>/<subsystem>/`; contracts live
  separately under `include/backend/contracts/<subsystem>/` and remain portable.
  Use `.hpp` for project C++ headers and `.h` for the named backend composition
  files; upstream and generated conventions remain unchanged.
- The SDK has a shared frontend and compile-time-selected backends. Stable NDK
  wrappers are reusable backend implementations, separate from Android 17's
  version-specific protocol, discovery, and private adaptation. JNI remains a
  version-independent backend option; the existing adapter is a test-only legacy
  fixture, not a production typed provider. Implement Android 17 only for
  private framework integration; do not spread version switches through shared
  code or invent other version backends.
- Select one `backend::DefaultBackend` composition consistently throughout each
  executable or library. A provider declares only the components it supplies;
  `backend::contracts::Backend` accepts a valid Context, HardwareBuffer, Parcel,
  or Audio component, and each frontend additionally checks the component it uses.
  An unrelated missing or invalid alias does not disable a valid component.
  Calls go directly to the
  selected component, without provider instances, function tables, or virtual
  backend dispatch. Provider component aliases select implementations; they are
  not an excuse for redundant public type aliases. Give each public type one
  canonical owning scope: for example, the selected backend component's
  `Audio::Format`. Frontend configuration records, builders and streams use
  that exact backend type directly; do not re-export it as
  `Configuration::Format` or `StreamBuilder::Format`. Use shared public types
  directly where appropriate, without identity-only wrappers or domain tags.
  Keep private implementation types private. These rules apply to new and
  touched APIs; migrate legacy callers gradually.
- Keep backends thin: native-shaped calls, platform transport, ownership and
  required native status handling belong there. Frontends own public
  configuration records, defaults, convenience aggregation and validation
  policy. Do not move frontend policy into a backend and then alias the complete
  backend as the frontend.
- Name the actual concept in a constrained template parameter list, for example
  `template<backend::contracts::media::Audio::Provider T = backend::DefaultBackend>`.
  Use the concept required by the implementation, not an invented catch-all
  constraint.
  This applies to consuming class, function and alias templates. C++ prohibits
  associated constraints on every concept definition, so a concept's own
  parameters remain unconstrained and its prerequisite concepts belong in the
  expression after `=`. See the `StreamBuilder` example in the code standards.
  Preserve intentionally unconstrained negative test fixtures, genuinely generic
  value/result aliases and `owned<T>`'s documented incomplete-type support.
- Exported codes, flags, and formats follow the closed factory-class contract:
  named nonthrowing factories return the exact code type, equality is
  nonthrowing, and public default/integer construction and integer casts are
  unavailable. Our factories are `constexpr`, not `consteval`; compatible
  runtime factories are allowed. This includes backend categorical parameters
  and results: native-shaped calls use their closed factory classes, with native
  integer construction/conversion private to the backend. Ordinary counts and
  IDs remain numeric. Typed native statuses preserve unknown failures through
  an explicit diagnostic accessor; mixed count/status APIs use `std::expected`.
  Concepts validate call shape and value operations without forcing constant
  evaluation. Frontends derive all categorical and error-code values from the
  selected backend's factory classes. Do not define mirrored frontend enums or
  factory classes, add an artificial second backend vocabulary, or remap values
  through ordinals or a second code identity. Frontend validation uses backend
  status factories; reported backend values and failures retain their exact
  types and identities, including unknown values. A frontend diagnostic record
  may add operation context without replacing or classifying the stored code.
- Aim for **zero-cost abstractions**: callers should not pay for unused
  features, and a useful abstraction should compile to the equivalent direct
  operation where practical. Prefer value types, RAII, views and compile-time
  composition. Avoid hidden allocation, copies, type erasure and dynamic
  dispatch; justify necessary runtime costs, especially on hot paths. Do not
  replace clear code with elaborate templates merely to claim zero cost.
- Require Clang and use `[[clang::trivial_abi]]` and
  `[[clang::always_inline]]` directly, without compiler portability macros.
  Apply forced inlining to small header-visible forwarding and mapping paths;
  keep substantial IPC/compiler operations as normal leaves.
- SDK object types are non-owning reference views by default. Their ordinary
  copies copy identity only; use `core::owned<T>` for automatic cleanup through
  `T::release()`. Views satisfy `core::Reference`, default-construct empty, and
  release empty values safely. Use explicit `owned<T>::adopt` for an existing
  ownership obligation and `detach()` to transfer it without cleanup. Optional
  `void copy(T&) noexcept` and `void copy_assign(T&) noexcept` hooks independently
  enable owning copy construction and assignment; ordinary view copying still
  never acquires or retains. Fallible duplication uses an explicit factory
  returning `std::expected<owned<T>, Error>`. Do not restore `ref<T>`, ownership
  detection, reflection helpers, or per-frontend borrowing machinery. See
  [docs/OWNERSHIP.md](docs/OWNERSHIP.md).
- Shape SDK responsibilities and operations roughly after Android's Java APIs,
  using idiomatic C++ ownership and value types. Recoverable API failures use
  `std::expected<T, E>`; when an operation has several distinct error types,
  use `std::variant<...>` as `E`. Do not collapse typed failures into exceptions
  or a universal string-only error.
- SDK platform features must expose Android functionality. Shared C++ code may
  provide ownership, validation, and composition around those operations; do not
  substitute an independent renderer or service implementation for an Android
  facility. Remove the custom software Canvas; an Android `libhwui` investigation
  is lower priority. After the build/layout work, focus on getting the new
  compiler working, then fill out the remaining SDK. Keep broad audits deferred
  and fix code as it is touched.
- New C++ wrappers around stable NDK APIs belong in
  `include/backend/ndk/<subsystem>/`, with implementations in
  `src/backend/ndk/<subsystem>/`. Prefer them whenever a usable public NDK API
  supplies the operation. The `ndk` directory identifies this concrete backend;
  it does not grant native dependencies to portable contracts or SDK headers.
- Isolate Android-version-specific code under `src/backend/android17/`,
  including bootstrap discovery, private Binder adapters, wire formats, AIDL
  snapshots, input transport, private ABI assumptions, and source locks. Group
  each subsystem's `bootstrap/` and `runtime/` roles separately; private
  declarations use `backend::android17::<subsystem>::detail`. Shared operation
  support under `src/backend/common/` is not a selectable backend.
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
- At runnable compiler and SDK checkpoints, install and exercise the current
  APK on an Android 17 emulator. Check the exec handoff, startup milestones,
  Binder errors, crashes, and supported interaction; retain logs and screenshots
  with the exact source revision, ABI, and APK checksum. A passing build does
  not replace an emulator run. Continue implementation while review is pending.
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
- Immediately before every PR submission, run `git pull --rebase origin main`.
  Resolve any conflicts and rerun the affected checks before submitting. This
  freshness check does not authorize a force push; coordinate any published
  history conflict instead of overwriting the remote branch.
- Submit a component's contract before its backend implementation, or include
  both in the same PR. Submit the frontend last, after its contract and backend
  are reviewable. A single focused PR containing all three is also allowed.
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
