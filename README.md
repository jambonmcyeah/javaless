# Android 17 ARM64 development APKs

These artifacts were built locally from source commit
[`e5fb89c79fe7e50ed0bb520a6b7d0f9237c7c2a4`](https://github.com/jambonmcyeah/javaless/commit/e5fb89c79fe7e50ed0bb520a6b7d0f9237c7c2a4).
They contain the adaptive framework Parcel-reader compiler and demo from that
revision, before the C++ SDK refactor. They are not GitHub Actions outputs.

- **ABI:** arm64-v8a; Android API 37 minimum and target.
- **Debug APK:** [apks-debug.apk](apks-debug.apk).
- **Non-debuggable APK:** [apks-release.apk](apks-release.apk).
- **Build verification and dependency provenance:** [apks-build-report.json](apks-build-report.json).
- **Native libraries:** [apks-native-libraries.zip](apks-native-libraries.zip).
- **Generated native AIDL:** [apks-generated-aidl.zip](apks-generated-aidl.zip).
- **SHA-256:** [SHA256SUMS](SHA256SUMS).

Both variants were signed with the same temporary development key. An older
installation signed with another key must be uninstalled before installing one
of these APKs; uninstalling removes that app's stored data.

The build verified the APK signatures, ZIP alignment, manifest, DEX absence,
exact native library contents, ARM64 machine type, 16 KiB ELF load-segment
alignment, and the replacement executable's interpreter. Its full symbol table
and dynamic dependencies were checked to exclude LLVM, LIEF, a VM, and the
reader interpreter after execve. LLVM17.0.4 and LIEF1.0.0 are linked only into
the bootstrap. The build used system LLVM17.0.6 for host tools.

No phone launch, drawing, touch, or Back test was performed by this build.
The included report explicitly records that limitation. Project and dependency
licenses are included inside the APKs under assets/licenses/.
