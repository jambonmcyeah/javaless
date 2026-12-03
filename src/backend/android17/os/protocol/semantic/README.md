# Android 17 semantic projections

These are explicit semantic inputs to the native codec generator. The AIDL
under `android/` is project-authored schema syntax used to declare the C++ SDK's
typed values. It is not copied from AOSP and does not define a device Parcel
layout.

`rect-projection.json` separates three identities:

- The exact upstream declaration-only `android.graphics.Rect` AIDL, copied from
  the immutable Android 17 frameworks/base revision recorded in the manifest.
  Its original bytes, license notice, Git blob identity and SHA-256 are retained
  under `../android/graphics/Rect.aidl`.
- The project-authored four-field semantic projection, with its own SHA-256.
- The authorized Nothing Metroid and Pixel 6 reference framework/DEX hashes
  against which the semantic field reads and writes have been checked.

The production `android17_rect_bindings` Bazel action validates all file and DEX
hashes, parses the opaque and projected AIDL with the genuine AOSP frontend,
checks the exact Java/field identities against the manifest, and emits the C,
C++ and LLVM headers together. The generated record is **unframed**: using a
structured AIDL spelling for a semantic projection does not add a size header
to Android Rect.

The projection fixes field identity and type. The bootstrap still binds the
running device's actual DEX independently for read and write, including field
order and proven vendor-only behavior. A source manifest does not establish a
physical-device Binder round trip or authorize guessed writer defaults.

The build action reads only its declared local inputs and performs no network
requests. Updating any pinned identity is an explicit source change.
