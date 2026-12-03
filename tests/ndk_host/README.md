# Host NDK Parcel adapter backed by AOSP

This test adapter lets the shared `backend::ndk::os::Parcel` wrapper call the NDK C
API on a host while using the repository's genuine, pinned `android::Parcel`
implementation for storage and serialization. It is separate from the older
`tests/ndk_stub` fixtures. It must be linked only into the dedicated host tests.

The opaque host `AParcel` owns an `android::Parcel` directly. It never receives
an Android platform `AParcel`, casts between the two implementations, or starts a
Binder thread pool. Its C API is not a complete
replacement for `libbinder_ndk`.

## Selected upstream behavior

The implementation selects the scalar, string, numeric/byte array, string-array
writer, cursor, ownership, and
object-free marshal/unmarshal glue from Android 17's NDK Binder implementation,
revision `ae266dcb706d083868578cfedce381ef44488a07`. `UPSTREAM.json` records the
source URLs, full upstream file hashes, selected functions, and adaptations.
Copyright notices and the Apache 2.0 license are retained.

Numeric reads and writes delegate to `android::Parcel`. The contiguous array
helpers retain the pinned NDK length validation, allocator ordering, and
`readInplace`/`writeInplace` behavior. String glue uses its
UTF-16 storage plus the original AOSP Unicode conversion functions. No test
fixture reimplements scalar packing, string encoding, or Parcel alignment.
The adapted glue omits warning logs, adds `noexcept`, and counts live host
owners for ownership assertions. Unexpected C++ exceptions terminate through
these boundaries; ordinary native failures retain the pinned NDK status code.

The shim deliberately preserves behavior that the shared C++ wrapper must
account for:

- NDK `setDataPosition` rejects negative positions but permits positions beyond
  the current data. A bounded reader must validate its own requested cursor.
- NDK Boolean reads interpret every nonzero encoded integer as `true`.
- NDK `readString` offers a null value to its allocator whenever the underlying
  `readString16Inplace` returns null, including malformed input. A wrapper that
  distinguishes malformed data from a null string must validate the input.
- Numeric array allocation happens before the native payload-size/read check.
  The shared reader preflights the complete padded extent against its own bound
  before asking the allocator to construct the result.
- NDK `unmarshal` writes through `writeInplace`, pads to a four-byte boundary,
  and leaves the cursor after that write. It does not reset the reader to zero.
- NDK `marshal` checks the actual internal buffer length, not the potentially
  larger size implied by an arbitrary cursor. Object-bearing Parcels are not
  marshalable; Binder and descriptor lifecycle tests retain them inside the
  same genuine AOSP Parcel instead of flattening them into object-free bytes.

The compiler bridge tests additionally select Binder references, nullable
`ParcelFileDescriptor`, and reply status headers. Their serialization and
descriptor duplication use the pinned AOSP implementations. The host `AIBinder`
wrapper has its own strong-reference count around `android::sp<IBinder>` and
does not emulate NDK proxy caching or platform pointer identity. Local-object
decoding can initialize AOSP `ProcessState` and log an unavailable Binder driver;
the test performs no Binder transaction and requires no driver or Android
service. These tests prove cleanup of acquired host references and real POSIX
descriptors, including a failure after partial decoding.

`FileDescriptor` and `ParcelFileDescriptor` are distinct wire types. The public
NDK functions select the latter's nullable presence and Parcelable framing.
They are not substitutes for Java's raw-file-descriptor Parcel operations.

The header declarations match the selected public NDK signatures. Android
availability and nullability attributes are omitted for host compilers; the
C++ declarations add `noexcept`. Non-null NDK argument preconditions still
apply. The `parcel_test_support.hpp` counter is a host-test facility, not an
NDK API or production ownership abstraction.

## Validation limits

The dedicated test compiles the production shared wrapper against this header
and links the actual Binder archives named by `binder_host-build.json`. Its
fixtures also use genuine `android::Parcel` writers and readers to check wire
compatibility. The fixture and adapter allocate no Android resources.

The focused direct host build passed **268 checks, 0 failures** with Clang 21,
C++23, `-Wall -Wextra -Werror`, and the checksum-verified native Bazel Binder
archives. The production wrapper also passed an actual NDK 30 ARM64/API 37
syntax check. It checks ownership and moves, scalar reads and writes against AOSP,
unaligned scalar cursors, truncation and seek bounds, view invalidation after
growth, nullable/Unicode strings, malformed string input, and UTF-8 allocation
limits. The invalid-UTF-8 and unterminated-string cases intentionally produce
upstream diagnostic log lines. Source hashes were unchanged during that run.

These host tests exercise the wrapper and selected pinned NDK glue. They do
not establish device Binder-driver behavior, vendor compatibility, JNI
interoperation, or Android linker behavior. Android builds continue to use
the installed NDK header and the phone's `libbinder_ndk`, with none of this
host adapter or vendored Binder linked into the post-exec executable.
