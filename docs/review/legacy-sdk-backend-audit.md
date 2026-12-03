# Historical SDK and backend review

**This is a coverage checkpoint, not a claim that the whole repository now meets current standards.** The historical inventory is complete; the contract/HardwareBuffer fixes and runtime review are recorded below. The remaining lifecycle, graphics, compiler and transport work must retain its explicit status until its focused PR is submitted and validated.

## Scope and provenance

The pre-PR checkpoint is `7749bd47d5d6fbeb8518ebf56364c6f4a8f1a552`, immediately before [PR #1](https://github.com/jambonmcyeah/javaless/pull/1) was opened at `2026-12-02T23:18:51Z`. The additional scope is every file changed by [PR #11](https://github.com/jambonmcyeah/javaless/pull/11), whose final merged commit is `54939728cead0c5983f6e559e6634152b6938b1d`.

The [file-by-file coverage manifest](legacy-sdk-backend-coverage.json) maps all **169** pre-PR SDK/backend files to **171** descendants at layout checkpoint `caf206ee05d33e6fc525b19d15d8188ce2ab2486`, and separately accounts for all **20** PR #11 paths. The old protocol subtree contributes 96 of those historical paths; the other 73 cover project core, SDK, bootstrap, runtime and native wrappers. No historical path is unmapped. Renames, splits and removed redundant APIs are recorded instead of resurrecting old code.

The user explicitly authorized this audit. Pinned upstream Java/AIDL/C++ snapshots keep their upstream conventions; they receive provenance and boundary review rather than a project-style rewrite. Host validation does not establish Android runtime or OEM compatibility.

## Focused review units

| Unit | Result | Validation and status |
| --- | --- | --- |
| A1 — stored error codes and empty geometry | [PR #28](https://github.com/jambonmcyeah/javaless/pull/28), `644be867f404d9518f36323cf490779b003874cf` | 16 contract, 143 HardwareBuffer, 18 boundary checks |
| A2 — canonical HardwareBuffer values | [PR #30](https://github.com/jambonmcyeah/javaless/pull/30), `e5c9a34126e0b71bbe5a31860a035b05d1bd3336` | Stacked after #28; same focused suites, provider composition and NDK ARM64 syntax |
| A3 — frontend HardwareBuffer validation | [PR #31](https://github.com/jambonmcyeah/javaless/pull/31), `8390013d6a52f604790d25e4265bbebfcec2495c` | Stacked after #30; 159 HardwareBuffer, 16 contract, 18 boundary checks and NDK ARM64 syntax |
| B1 — Activity state and callback contract | [PR #32](https://github.com/jambonmcyeah/javaless/pull/32), `a74673893583eb874aecbda2d06656189511f79e` | 51 core, 162 lifecycle checks across 22 pinned paths, source/boundary tests and NDK syntax |
| B2 — legacy frontend and Canvas removal | In progress | Canonical Context/Window/capability/input migration and checked geometry remain coordinated with runtime integration |
| C1 — input transport | [PR #29](https://github.com/jambonmcyeah/javaless/pull/29) | Initial head `5545d8b356608d52f01a60c9b73ecacf832235fd` passed 591 socket/packet and 63 ownership checks; callback caller correction is still required before readiness |
| C2/C3 — Binder/framework/graphics adapters | Reviewed with findings | RAII and framing reviewed; WireError migration, checked Rect subtraction and Canvas removal remain explicit work |
| C4 — Bundle codec/composition/logging | Reviewed; no new blocker | Typed bounded decoding and lifetime/cursor behavior inspected |
| D — bootstrap/compiler/handoff/Parcel readers | Pending | Preserve working compiler stack; review follows its capture and current version-seam refactors |
| P — protocol sources and locks | Provenance reviewed | 8 interface and 7 service locks, 6 protocol tests, bind/lifecycle/window checks, manual 7 input + 2 flag snapshot hashes pass |

## Outstanding findings

Every item below is unresolved at this checkpoint. A submitted neighboring PR does not silently close it.

- **F1:** Legacy core::ErrorCode remains a raw public enum. Keep identity during lifecycle migration; replace it atomically with its callers, without mirrored code vocabularies.
- **F2:** tests/backends/contracts/selected.hpp omits core/semantic.hpp and fails when included independently; add the direct include.
- **F3:** Capabilities::Capability and HardwareBufferUsage::Flag plus concrete component/namespace aliases retain some canonical-scope debt. Context/Window contract shape was kept stable for the coordinated migration; not certified compliant.
- **F4:** Custom SDK Canvas remains until the queued removal PR; graphics frame-size policy and callback dispatch remain in native adapters.
- **F5:** WindowSession subtracts signed32 Rect edges before validation; widen to int64 and validate conversion before extent/relayout/draw/logging. Coordinated correction pending after generated Rect integration.
- **F6:** HardwareBuffer still exposes native AHardwareBuffer_Desc/raw uint64 usage overloads to GraphicsBridge. Closed native categorical values and public configuration ownership need a coordinated follow-up; typed frontend improvements do not certify these native APIs.
- **F7:** BinderCall/framework/restart/client/ParcelReader graph still throws/catches WireError for ordinary failures. Convert fallible factories and the complete caller graph to typed expected results; blanket noexcept would turn valid failures into process termination.
- **F8:** PlatformBinder writeString narrows a size to int32 without a local range guard; current callers are short literals/names. Diagnostic pointer/name assumptions remain in bool/string service APIs.
- **F9:** Seven input source snapshots and two build-flag snapshots match their locks, but no dedicated current host integrity regression references those manifests. Add source-provenance checks alongside existing bind/lifecycle/window checks.
- **F10:** build-flags-lock.json observed_flag_evidence uses the old four-parent relative path after moving protocol one level deeper; target path is broken although evidence/release-restart-flags.txt exists.

The input transport callback issue is tracked separately in C1: the runtime caller still throws `WireError` after an expected application failure, which would cross the new nonthrowing transport boundary. The caller must propagate the typed failure before C1 is called ready.

## Review evidence and limits

The contract review covered the current descendants of PR #11: provider selection, closed factory values, exact error/description types, ownership requirements, Context/Window/HardwareBuffer/Parcel contracts, selected configuration, relevant Bazel targets, host runner, boundary guard and tests, and architecture/standards/ownership documentation. It found the fixed alias/empty-value issues and the outstanding fixture include/type-scope issues above. Current unified Parcel semantics supersede the old separate Reader/Writer contract; deleted forms were not restored.

The runtime review inspected every assigned input, lifecycle, Binder, framework, restart, client transaction, graphics, WindowSession declaration, Bundle codec/composition and logging path. Its remaining exceptions and private ABI assumptions are recorded explicitly in the manifest. The process is not complete until D and the remaining B work replace their pending statuses with reviewed dispositions and final PR/validation evidence.

No new emulator or device run is claimed. Full APK/LLVM builds are delegated to GitHub CI. The known working device checkpoint is preserved separately from these focused fixes.
