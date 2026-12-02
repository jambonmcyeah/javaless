#pragma once

#include <android/binder_auto_utils.h>
#include <android/binder_parcel.h>

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_set>

namespace execapp {

class WireError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct WireRect {
  int32_t left = 0;
  int32_t top = 0;
  int32_t right = 0;
  int32_t bottom = 0;
};

// Reads Java Parcel wire values through the public NDK Parcel transport.
// Position advances on success. No borrowed Binder references escape this class.
class ParcelReader {
 public:
  explicit ParcelReader(const AParcel* parcel) : parcel_(parcel) {
    if (!parcel_) throw WireError("null Parcel");
  }

  const AParcel* parcel() const { return parcel_; }
  int32_t position() const { return AParcel_getDataPosition(parcel_); }
  int32_t size() const { return AParcel_getDataSize(parcel_); }
  int32_t remaining() const { return size() - position(); }

  [[noreturn]] void fail(const std::string& message) const {
    throw WireError(message + " at Parcel byte " + std::to_string(position()));
  }
  void check(binder_status_t status, const char* operation) const {
    if (status != STATUS_OK) fail(std::string(operation) + " status=" + std::to_string(status));
  }
  void skipBytes(int64_t count) {
    if (count < 0 || count > remaining()) fail("truncated field");
    check(AParcel_setDataPosition(parcel_, position() + static_cast<int32_t>(count)), "seek");
  }
  void words(int32_t count) {
    if (count < 0) fail("negative field count");
    skipBytes(static_cast<int64_t>(count) * 4);
  }
  int32_t i32() {
    int32_t value = 0;
    check(AParcel_readInt32(parcel_, &value), "readInt32");
    return value;
  }
  int64_t i64() {
    int64_t value = 0;
    check(AParcel_readInt64(parcel_, &value), "readInt64");
    return value;
  }
  bool boolean() {
    const int32_t value = i32();
    if (value != 0 && value != 1) fail("invalid boolean/presence marker");
    return value != 0;
  }
  ndk::SpAIBinder binder(bool required = false) {
    AIBinder* value = nullptr;
    check(AParcel_readStrongBinder(parcel_, &value), "readStrongBinder");
    ndk::SpAIBinder owned(value);
    if (required && !owned.get()) fail("required Binder is null");
    return owned;
  }
  WireRect rect() {
    WireRect result;
    result.left = i32(); result.top = i32();
    result.right = i32(); result.bottom = i32();
    return result;
  }
  int32_t count(const char* description, bool nullable = true, int32_t maximum = 4096) {
    const int32_t value = i32();
    if (value < (nullable ? -1 : 0) || value > maximum) fail(std::string("invalid ") + description);
    return value;
  }
  void requireNull(const char* description) {
    if (i32() != 0) fail(std::string("unsupported non-null ") + description);
  }
  void requireEmptyList(const char* description) {
    if (count(description) > 0) fail(std::string("unsupported nonempty ") + description);
  }
  // Returns whether the string was present. Bounds include its terminating zero.
  bool skipString8() { return skipStringUnits(1); }
  bool skipString16() { return skipStringUnits(2); }
  void strings8(int32_t count) { for (int32_t i = 0; i < count; ++i) skipString8(); }
  void stringArray8() { strings8(count("String8 array")); }
  void stringArray16() {
    const int32_t n = count("String16 array");
    for (int32_t i = 0; i < n; ++i) skipString16();
  }
  std::string string16() {
    StringStorage storage;
    check(AParcel_readString(parcel_, &storage, allocateString), "readString16");
    if (storage.is_null) fail("required string is null");
    if (!storage.value.empty()) storage.value.pop_back();  // NDK allocator length includes NUL.
    return storage.value;
  }
  void skipBundle() {
    const int32_t bytes = i32();
    if (bytes == -1 || bytes == 0) return;
    if (bytes < 0 || bytes % 4 != 0) fail("invalid Bundle length");
    const int32_t magic = i32();
    if (magic != 0x4c444e42 && magic != 0x4c444e44) fail("invalid Bundle magic");
    skipBytes(bytes);
    // Android 17 BaseBundle writes this outside the length-framed map payload.
    (void)boolean();  // mHasIntent
  }

  std::unordered_set<int32_t> parsed_application_info_positions;

 private:
  struct StringStorage { std::string value; bool is_null = false; };
  static bool allocateString(void* cookie, int32_t length, char** out) {
    auto& storage = *static_cast<StringStorage*>(cookie);
    if (length == -1) { storage.is_null = true; *out = nullptr; return true; }
    if (length <= 0 || length > 8192) return false;
    storage.value.resize(static_cast<size_t>(length));
    *out = storage.value.data();
    return true;
  }
  bool skipStringUnits(int32_t unit_size) {
    const int32_t units = i32();
    if (units == -1) return false;
    if (units < 0 || units > 1024 * 1024) fail("invalid string length");
    const int64_t bytes = (static_cast<int64_t>(units) + 1) * unit_size;
    skipBytes((bytes + 3) & ~int64_t{3});
    return true;
  }
  const AParcel* parcel_;
};

// These consume object contents, not a preceding writeTypedObject presence marker.
void skipConfiguration(ParcelReader& reader, WireRect* window_bounds = nullptr);
void skipActivityWindowInfo(ParcelReader& reader, WireRect* task_bounds = nullptr);

}  // namespace execapp
