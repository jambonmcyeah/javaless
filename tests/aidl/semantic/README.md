# Explicit semantic projections

`android/graphics/Rect.aidl` is a project-authored description of the four public
Android `Rect` integer values, used only to generate the C/LLVM/C++ semantic API
for an otherwise declaration-only Parcelable. It is not an AOSP source file or
a replacement framework implementation.

`rect-projection.json` records the projection's SHA-256 and the exact authorized
Nothing Metroid and Pixel 6 framework/DEX reference identities. The real AOSP
DEX loader verifies those inputs. The new record binder independently proves
`readFromParcel(Parcel)` and `writeToParcel(Parcel, int)` field dataflow against
each fixture. Its generated member indices need not match actual Parcel order.

The AIDL spelling supplies field identities and types. Its structured-Parcelable
syntax does **not** add a size header to Android Rect: emit it as an explicit
semantic projection of the opaque declaration, with `sized_parcelable = false`,
and use the actual DEX-bound record plan for serialization. A device's added
read fields can be consumed separately; added write fields still need a value
proved by that device's writer, never a default guessed from this projection.

These are host source/binding fixtures. They do not establish a physical-device
Binder round trip, an actual Java-generated Parcel oracle, or compatibility
with untested Android versions.
