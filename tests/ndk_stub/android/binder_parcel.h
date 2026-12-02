#pragma once

// Test-only transport for the production Parcel decoder. Strings and integer
// fields use Android's little-endian, four-byte-aligned Parcel representation.
// Binder objects use a side table and a 24-byte slot; this does not emulate the
// Binder driver, IPC, Java, or vendor Parcelable layouts.
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using binder_status_t = int32_t;
constexpr binder_status_t STATUS_OK = 0;
constexpr binder_status_t STATUS_BAD_VALUE = -22;
constexpr binder_status_t STATUS_NOT_ENOUGH_DATA = -61;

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

inline int32_t AParcel_getDataPosition(const AParcel* parcel) {
  return parcel->position;
}
inline int32_t AParcel_getDataSize(const AParcel* parcel) {
  return static_cast<int32_t>(parcel->bytes.size());
}
inline binder_status_t AParcel_setDataPosition(const AParcel* parcel, int32_t position) {
  if (position < 0 || position > AParcel_getDataSize(parcel)) return STATUS_BAD_VALUE;
  parcel->position = position;
  return STATUS_OK;
}

inline binder_status_t AParcel_readInt32(const AParcel* parcel, int32_t* value) {
  if (AParcel_getDataSize(parcel) - parcel->position < 4) return STATUS_NOT_ENOUGH_DATA;
  const auto* bytes = parcel->bytes.data() + parcel->position;
  const uint32_t bits = uint32_t{bytes[0]} | (uint32_t{bytes[1]} << 8) |
      (uint32_t{bytes[2]} << 16) | (uint32_t{bytes[3]} << 24);
  std::memcpy(value, &bits, sizeof(bits));
  parcel->position += 4;
  return STATUS_OK;
}

inline binder_status_t AParcel_readInt64(const AParcel* parcel, int64_t* value) {
  if (AParcel_getDataSize(parcel) - parcel->position < 8) return STATUS_NOT_ENOUGH_DATA;
  uint64_t bits = 0;
  for (int i = 0; i < 8; ++i) {
    bits |= uint64_t{parcel->bytes[static_cast<size_t>(parcel->position + i)]} << (8 * i);
  }
  std::memcpy(value, &bits, sizeof(bits));
  parcel->position += 8;
  return STATUS_OK;
}

using AParcel_stringAllocator = bool (*)(void*, int32_t, char**);
inline binder_status_t AParcel_readString(const AParcel* parcel, void* context,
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

inline binder_status_t AParcel_readStrongBinder(const AParcel* parcel, AIBinder** value) {
  if (AParcel_getDataSize(parcel) - parcel->position < 24) return STATUS_NOT_ENOUGH_DATA;
  const auto found = parcel->binder_objects.find(parcel->position);
  if (found == parcel->binder_objects.end()) return STATUS_BAD_VALUE;
  parcel->position += 24;
  *value = found->second;
  AIBinder_incStrong(*value);
  return STATUS_OK;
}
