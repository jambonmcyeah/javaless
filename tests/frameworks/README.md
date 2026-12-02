# Android 17 framework corpus

These exact framework archives are checked into the repository so CI can
exercise native reader generation without a developer's local files or another
ROM download. `manifest.json` pins the archive sizes and SHA-256 hashes, every
root DEX entry, and the available origin evidence. A mismatched fixture fails
the corpus check before invoking the native compiler on it.

| Fixture | Bytes | Origin and API evidence |
| --- | ---: | --- |
| `nothing-metroid/framework.jar` | 49,408,066 | User-supplied file attributed to Nothing Metroid. The supplied `ExecApp` device log reports Android 17/API37; no independent ROM extraction proves the uploaded JAR's build identity. |
| `nothing-metroid/nt-framework.jar` | 173,017 | User supplied this vendor companion while investigating the same Nothing framework. Its archive and DEX hashes are pinned; its build identity has not been independently verified. |
| `pixel-6/framework.jar` | 48,701,389 | Extracted from Google's Pixel6 `oriole` Android17 OTA. Both OTA metadata and the extracted `/system/build.prop` report API37. |

The Pixel fixture's `provenance.json`, `extraction.json` and `build.prop` preserve
the official source URL and extraction evidence. The source was read using HTTP
ranges and verified payload-operation hashes. **The entire OTA and entire system
partition hashes were not verified**; the manifest retains those limitations.

Each main framework JAR contains five DEX entries; the Nothing companion contains
one. They remain ordinary Git binary
files, so an ordinary checkout obtains exactly the tested input. Do not unpack
or modify them in place. Add a separate labelled fixture when adding a new ROM;
record the new hash and source evidence in the manifest deliberately. No other
manufacturer is represented by this corpus yet.

## Running the check

Use the declared system LLVM/LLD installation and the native Bazel AOSP DEX and
Binder archives. The owned pre-exec sample reader uses the same Binder library
as the application bootstrap.
Bazel configures the former automatically from the installed LLVM 17 development
files, matching LLD ELF/Common archives and headers. For a direct invocation,
first create that declaration with `tools/system_llvm.py configure`:

```sh
python3 tools/system_llvm.py configure \
  --llvm-config /usr/bin/llvm-config-17 \
  --output /path/to/declared-llvm
```

Build the native archives, then run the corpus:

```sh
bazel build //:dex_host //:binder_host
python3 tools/test_framework_corpus.py \
  --llvm-config /path/to/declared-llvm/bin/llvm-config \
  --system-llvm-prefix /path/to/declared-llvm \
  --aosp-dex-manifest bazel-bin/dex_host-build.json \
  --aosp-binder-manifest bazel-bin/binder_host-build.json \
  --output evidence/framework-corpus.json
```

With no `--framework` argument, the runner selects this repository's manifest.
`--manifest tests/frameworks/manifest.json` selects it explicitly. Additional
developer inputs can be supplied as `--framework label=/path/framework.jar`;
provide `--manifest` as well to run the pinned corpus and those inputs together.
Supplying only `--framework` selects only those explicitly supplied inputs.

The probe compiles once in C++23, linking the recorded LLD ELF/Common archives
before the actual shared LLVM libraries. Python's standard ZIP library extracts
bounded root `classes*.dex` entries to a temporary directory. AOSP libdexfile verifies and parses DEX;
the project reader analyzer, LLVM and LLD then generate a complete ELF DSO.
The host loader loads that DSO from a sealed memfd, resolving its Binder imports
against an explicitly fake host Binder library. Each scenario receives
an independent result, and any failed scenario gives the command a nonzero exit
status without hiding other fixture results.

## Explicit source-inspection scenarios

Manifest schema 2 adds companion archives and named synthetic scenarios. Both
Nothing scenarios load the same pinned main and vendor JARs into one AOSP-backed
catalog. The default scenarios keep all static primitive values at zero and
boolean gates false for Nothing and Pixel. The additional
`nothing-metroid@enable-perf` scenario declares these assumptions:

| Assumption | Modeled value |
| --- | --- |
| `ApplicationInfo.ENABLE_PERF` | `true` (`1` as a Java boolean field) |
| `ApplicationInfo.mApplicationInfoExt` receiver | `android.content.pm.NtApplicationInfoImpl` |
| That receiver's class loader | `null`, explicitly modeled for source inspection |

These values live in fixture metadata and the test probe. The production
compiler has no manufacturer-specific overrides. The probe resolves the
concrete method in the supplied DEX, and the scenario requires the analyzed
source set to contain
`NtApplicationInfoImpl.init(ApplicationInfo, Parcel)`. It also requires every
declared override to be used. A run that skips the vendor branch cannot report
this scenario as passed.

The Class metadata callbacks in the test probe derive `getClass`, `isPrimitive`
and `isArray` from the explicitly modeled descriptors. Class-loader queries need
an explicit profile entry; no arbitrary framework methods are executed. The
device bootstrap obtains these values through its real JNI snapshot instead.
The JSON report includes the complete profile, used assumptions, source methods,
resolved constants, companion archive hashes and DEX inventories.

The host test runner invokes this manifest by default when its LLVM and AOSP DEX
dependencies are available; CI supplies both. Its JSON report is retained in
Bazel's undeclared test outputs and uploaded with the host-test artifacts.
`EXECAPP_FRAMEWORK_CORPUS` can add developer inputs as a JSON array of
`label=/path/framework.jar` strings.

## What a passing report establishes

For `ApplicationInfo(Parcel)` and `Configuration.readFromParcel(Parcel)`, the
report records analyzed instruction/register counts, emitted native byte counts,
and whether the generated code loaded into a read/execute mapping. It records
the actual host LLVM/LLD versions, target, library hashes, fixture hashes and
compiler inputs. Unlisted static primitive fields default to zero, unlisted
boolean gates default to false, and unlisted reference fields are modeled as
nonnull instances of their declared type. Scenario-specific assumptions are
reported separately; they are not observations of device state.

**RX mapping is not invocation.** These fixtures do not provide valid Android
writer samples, so the corpus probe does not call the generated function on real
Parcels. A successful report does not prove a writer round trip, Android ARM64
execution, permission/service behavior, or device compatibility. Portable
synthetic native-compiler tests remain separate evidence. Device writer probes
and real Android execution remain necessary acceptance gates.
