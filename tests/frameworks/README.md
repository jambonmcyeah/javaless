# Android 17 framework corpus

These exact `framework.jar` files are checked into the repository so CI can
exercise native reader generation without a developer's local files or another
ROM download. `manifest.json` pins the archive sizes and SHA-256 hashes, every
root DEX entry, and the available origin evidence. A mismatched fixture fails
the corpus check before invoking the native compiler on it.

| Fixture | Bytes | Origin and API evidence |
| --- | ---: | --- |
| `nothing-metroid/framework.jar` | 49,408,066 | User-supplied file attributed to Nothing Metroid. The supplied `ExecApp` device log reports Android 17/API37; no independent ROM extraction proves the uploaded JAR's build identity. |
| `pixel-6/framework.jar` | 48,701,389 | Extracted from Google's Pixel6 `oriole` Android17 OTA. Both OTA metadata and the extracted `/system/build.prop` report API37. |

The Pixel fixture's `provenance.json`, `extraction.json` and `build.prop` preserve
the official source URL and extraction evidence. The source was read using HTTP
ranges and verified payload-operation hashes. **The entire OTA and entire system
partition hashes were not verified**; the manifest retains those limitations.

The fixture JARs contain five DEX entries each. They remain ordinary Git binary
files, so an ordinary checkout obtains exactly the tested input. Do not unpack
or modify them in place. Add a separate labelled fixture when adding a new ROM;
record the new hash and source evidence in the manifest deliberately. No other
manufacturer is represented by this corpus yet.

## Running the check

Use an installed LLVM and a host LIEF installation:

```sh
python3 tools/test_framework_corpus.py \
  --llvm-config /usr/bin/llvm-config-17 \
  --lief-prefix /path/to/host-lief \
  --output evidence/framework-corpus.json
```

With no `--framework` argument, the runner selects this repository's manifest.
`--manifest tests/frameworks/manifest.json` selects it explicitly. Additional
developer inputs can be supplied as `--framework label=/path/framework.jar`;
provide `--manifest` as well to run the pinned corpus and those inputs together.
Supplying only `--framework` selects only those explicitly supplied inputs.

The probe compiles once in C++23, using the actual shared-library flags reported
by the installed `llvm-config`. Python's standard ZIP library safely extracts
bounded root `classes*.dex` entries to a temporary directory. LIEF parses DEX;
the project reader analyzer and LLVM then generate native code. Each JAR receives
an independent result, and any failed fixture gives the command a nonzero exit
status without hiding other fixture results.

The host test runner invokes this manifest by default when its LLVM and LIEF
dependencies are available; CI supplies both. Its JSON report is retained in
Bazel's undeclared test outputs and uploaded with the host-test artifacts.
`EXECAPP_FRAMEWORK_CORPUS` can add developer inputs as a JSON array of
`label=/path/framework.jar` strings.

## What a passing report establishes

For `ApplicationInfo(Parcel)` and `Configuration.readFromParcel(Parcel)`, the
report records analyzed instruction/register counts, emitted native byte counts,
and whether the generated code loaded into a read/execute mapping. It records
the actual host LLVM version, target, library hashes, fixture hashes and compiler
inputs. The inspection resolver deliberately models static primitive fields as
zero and static boolean gates as false; it does not execute framework methods.

**RX mapping is not invocation.** These fixtures do not provide valid Android
writer samples, so the corpus probe does not call the generated function on real
Parcels. A successful report does not prove a writer round trip, Android ARM64
execution, permission/service behavior, or device compatibility. Portable
synthetic native-compiler tests remain separate evidence. Device writer probes
and real Android execution remain necessary acceptance gates.
