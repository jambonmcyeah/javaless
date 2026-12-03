#pragma once

// Test-only transport for the production Parcel decoder. Strings and integer
// fields use Android's little-endian, four-byte-aligned Parcel representation.
// Binder objects use a side table and a 24-byte slot; this does not emulate the
// Binder driver, IPC, Java, or vendor Parcelable layouts.
#include <cstdint>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <map>
#include <limits>
#include <new>
#include <string>
#include <vector>

using binder_status_t = int32_t;
constexpr binder_status_t STATUS_OK = 0;
constexpr binder_status_t STATUS_BAD_VALUE = -22;
constexpr binder_status_t STATUS_NOT_ENOUGH_DATA = -61;
constexpr binder_status_t STATUS_NO_MEMORY = -12;
constexpr binder_status_t STATUS_INVALID_OPERATION = -38;
constexpr binder_status_t STATUS_UNEXPECTED_NULL = (-2147483647 - 1) + 8;

struct AIBinder {
  int32_t identity = 0;
  int32_t references = 1;
};

inline void AIBinder_incStrong(AIBinder* binder) {
  if (binder) ++binder->references;
}
inline void AIBinder_decStrong(AIBinder* binder) {
  if (binder && --binder->references < 0) std::abort();
}

struct AParcel {
  std::vector<uint8_t> bytes;
  mutable int32_t position = 0;
  std::map<int32_t, AIBinder*> binder_objects;
};

// Compiler tests build these same bounded fake operations as a shared C-ABI
// library. The generated ELF must resolve ordinary NDK-shaped imports through
// the host loader; inline-only protocol tests retain their small build graph.
#if defined(EXECAPP_BUILD_TEST_BINDER_LIBRARY)
#define EXECAPP_TEST_PARCEL_API __attribute__((visibility("default")))
#else
#define EXECAPP_TEST_PARCEL_API inline
#endif

extern "C" {

EXECAPP_TEST_PARCEL_API AParcel* AParcel_create() {
  return new (std::nothrow) AParcel;
}

EXECAPP_TEST_PARCEL_API void AParcel_delete(AParcel* parcel) {
  delete parcel;
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_unmarshal(
    AParcel* parcel, const uint8_t* buffer, size_t length) {
  if (!parcel || (!buffer && length != 0) ||
      length > static_cast<size_t>(std::numeric_limits<int32_t>::max())) return STATUS_BAD_VALUE;
  try {
    if (length == 0) parcel->bytes.clear();
    else parcel->bytes.assign(buffer, buffer + length);
    parcel->binder_objects.clear();
    // Matches the real implementation's writeInplace cursor behavior. The
    // caller must reset to zero before interpreting a serialized sample.
    parcel->position = static_cast<int32_t>(length);
    return STATUS_OK;
  } catch (...) {
    return STATUS_NO_MEMORY;
  }
}

EXECAPP_TEST_PARCEL_API int32_t AParcel_getDataPosition(const AParcel* parcel) {
  return parcel->position;
}
EXECAPP_TEST_PARCEL_API int32_t AParcel_getDataSize(const AParcel* parcel) {
  return static_cast<int32_t>(parcel->bytes.size());
}
EXECAPP_TEST_PARCEL_API binder_status_t AParcel_setDataPosition(const AParcel* parcel, int32_t position) {
  if (position < 0) return STATUS_BAD_VALUE;
  parcel->position = position;
  return STATUS_OK;
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_readInt32(const AParcel* parcel, int32_t* value) {
  if (AParcel_getDataSize(parcel) - parcel->position < 4) return STATUS_NOT_ENOUGH_DATA;
  const auto* bytes = parcel->bytes.data() + parcel->position;
  const uint32_t bits = uint32_t{bytes[0]} | (uint32_t{bytes[1]} << 8) |
      (uint32_t{bytes[2]} << 16) | (uint32_t{bytes[3]} << 24);
  std::memcpy(value, &bits, sizeof(bits));
  parcel->position += 4;
  return STATUS_OK;
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_readInt64(const AParcel* parcel, int64_t* value) {
  if (AParcel_getDataSize(parcel) - parcel->position < 8) return STATUS_NOT_ENOUGH_DATA;
  uint64_t bits = 0;
  for (int i = 0; i < 8; ++i) {
    bits |= uint64_t{parcel->bytes[static_cast<size_t>(parcel->position + i)]} << (8 * i);
  }
  std::memcpy(value, &bits, sizeof(bits));
  parcel->position += 8;
  return STATUS_OK;
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_readBool(const AParcel* parcel, bool* value) noexcept {
  int32_t integer = 0;
  const auto status = AParcel_readInt32(parcel, &integer);
  if (status == STATUS_OK) *value = integer != 0;
  return status;
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_readFloat(const AParcel* parcel, float* value) noexcept {
  int32_t integer = 0;
  const auto status = AParcel_readInt32(parcel, &integer);
  if (status == STATUS_OK) *value = std::bit_cast<float>(integer);
  return status;
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_readDouble(const AParcel* parcel, double* value) noexcept {
  int64_t integer = 0;
  const auto status = AParcel_readInt64(parcel, &integer);
  if (status == STATUS_OK) *value = std::bit_cast<double>(integer);
  return status;
}

inline binder_status_t execapp_test_write_bits(AParcel* parcel, uint64_t value, int32_t width) noexcept {
  if (!parcel || parcel->position < 0 || parcel->position > AParcel_getDataSize(parcel) ||
      parcel->position > std::numeric_limits<int32_t>::max() - width) return STATUS_BAD_VALUE;
  const auto end = static_cast<size_t>(parcel->position + width);
  if (end > parcel->bytes.size()) parcel->bytes.resize(end);
  for (int32_t index = 0; index < width; ++index)
    parcel->bytes[static_cast<size_t>(parcel->position + index)] = static_cast<uint8_t>(value >> (index * 8));
  parcel->position += width;
  return STATUS_OK;
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_writeInt32(AParcel* parcel, int32_t value) noexcept {
  return execapp_test_write_bits(parcel, static_cast<uint32_t>(value), 4);
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_writeInt64(AParcel* parcel, int64_t value) noexcept {
  return execapp_test_write_bits(parcel, static_cast<uint64_t>(value), 8);
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_writeBool(AParcel* parcel, bool value) noexcept {
  return AParcel_writeInt32(parcel, value ? 1 : 0);
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_writeFloat(AParcel* parcel, float value) noexcept {
  return AParcel_writeInt32(parcel, std::bit_cast<int32_t>(value));
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_writeDouble(AParcel* parcel, double value) noexcept {
  return AParcel_writeInt64(parcel, std::bit_cast<int64_t>(value));
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_writeString(
    AParcel* parcel, const char* value, int32_t length) noexcept {
  if (length == -1 && value == nullptr) return AParcel_writeInt32(parcel, -1);
  if (!value || length < 0) return STATUS_BAD_VALUE;
  // This legacy fixture supports ASCII only. The separate ndk_host target
  // tests full Unicode conversion against genuine AOSP Parcel code.
  for (int32_t index = 0; index < length; ++index)
    if (static_cast<unsigned char>(value[index]) > 0x7f) return STATUS_BAD_VALUE;
  const auto prefix = AParcel_writeInt32(parcel, length);
  if (prefix != STATUS_OK) return prefix;
  for (int32_t index = 0; index <= length; ++index) {
    const auto status = execapp_test_write_bits(parcel, index < length ? value[index] : 0, 2);
    if (status != STATUS_OK) return status;
  }
  const auto padding = (4 - (parcel->position & 3)) & 3;
  return padding == 0 ? STATUS_OK : execapp_test_write_bits(parcel, 0, padding);
}

using AParcel_stringAllocator = bool (*)(void*, int32_t, char**);
EXECAPP_TEST_PARCEL_API binder_status_t AParcel_readString(const AParcel* parcel, void* context,
                                         AParcel_stringAllocator allocate) {
  int32_t units = 0;
  const auto status = AParcel_readInt32(parcel, &units);
  if (status != STATUS_OK) return status;
  char* output = nullptr;
  if (units == -1) return allocate(context, -1, &output) ? STATUS_OK : STATUS_BAD_VALUE;
  const int64_t payload = (int64_t{units} + 1) * 2;
  const int64_t padded = (payload + 3) & ~int64_t{3};
  if (units < 0 || padded > AParcel_getDataSize(parcel) - parcel->position) {
    return STATUS_NOT_ENOUGH_DATA;
  }
  // Source-derived fixtures deliberately use ASCII. Reject other UTF-16 code
  // units rather than pretending this stub is the NDK's Unicode converter.
  std::string utf8;
  for (int32_t i = 0; i < units; ++i) {
    const auto index = static_cast<size_t>(parcel->position + i * 2);
    if (parcel->bytes[index] > 0x7f || parcel->bytes[index + 1] != 0) {
      return STATUS_BAD_VALUE;
    }
    utf8.push_back(static_cast<char>(parcel->bytes[index]));
  }
  const auto terminator = static_cast<size_t>(parcel->position + units * 2);
  if (parcel->bytes[terminator] != 0 || parcel->bytes[terminator + 1] != 0) {
    return STATUS_BAD_VALUE;
  }
  parcel->position += static_cast<int32_t>(padded);
  if (!allocate(context, static_cast<int32_t>(utf8.size() + 1), &output) || !output) {
    return STATUS_BAD_VALUE;
  }
  std::memcpy(output, utf8.c_str(), utf8.size() + 1);
  return STATUS_OK;
}

EXECAPP_TEST_PARCEL_API binder_status_t AParcel_readStrongBinder(const AParcel* parcel, AIBinder** value) {
  if (AParcel_getDataSize(parcel) - parcel->position < 24) return STATUS_NOT_ENOUGH_DATA;
  const auto found = parcel->binder_objects.find(parcel->position);
  if (found == parcel->binder_objects.end()) return STATUS_BAD_VALUE;
  parcel->position += 24;
  *value = found->second;
  AIBinder_incStrong(*value);
  return STATUS_OK;
}

}  // extern "C"

#undef EXECAPP_TEST_PARCEL_API
