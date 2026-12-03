#include "backend/android17/os/parcel/parcel_wire.hpp"

#include <algorithm>

namespace backend::android17::os::detail::parcel_wire {

Value Number(int64_t number) { return Value{number, -1, false, true}; }
Value Object(bool present, int32_t length) {
  return Value{present ? 1 : 0, length, true, true};
}

void RequireBytes(Reader& reader, int64_t bytes) {
  const int32_t position = reader.position();
  const int32_t size = reader.size();
  if (bytes < 0 || position < 0 || size < position || bytes > int64_t{size} - position)
    reader.fail("truncated field");
}

int32_t Read32(Reader& reader) {
  RequireBytes(reader, 4);
  const int32_t start = reader.position();
  const int32_t value = reader.i32();
  if (reader.position() != start + 4) reader.fail("reader did not consume one int32");
  return value;
}

int64_t Read64(Reader& reader) {
  RequireBytes(reader, 8);
  const int32_t start = reader.position();
  const int64_t value = reader.i64();
  if (reader.position() != start + 8) reader.fail("reader did not consume one int64");
  return value;
}

void Skip(Reader& reader, int64_t bytes) {
  RequireBytes(reader, bytes);
  const int32_t start = reader.position();
  reader.skipBytes(bytes);
  if (int64_t{reader.position()} != int64_t{start} + bytes)
    reader.fail("reader did not consume the requested bytes");
}

bool Boolean(Reader& reader) {
  const int32_t value = Read32(reader);
  if (value != 0 && value != 1) reader.fail("invalid boolean/presence marker");
  return value != 0;
}

Value String(Reader& reader, uint32_t unit_size, const Limits& limits) {
  const int32_t offset = reader.position();
  const int32_t units = Read32(reader);
  if (units == -1) return Object(false);
  if (units < 0 || static_cast<uint32_t>(units) > limits.max_string_units) {
    reader.fail("invalid string length " + std::to_string(units) +
                " (length_offset=" + std::to_string(offset) + ")");
  }
  const int64_t bytes = (int64_t{units} + 1) * unit_size;
  Skip(reader, (bytes + 3) & ~int64_t{3});
  return Object(true, units);
}

int32_t Count(Reader& reader, uint32_t maximum) {
  const int32_t count = Read32(reader);
  if (count < -1 || (count >= 0 && static_cast<uint32_t>(count) > maximum))
    reader.fail("invalid container count " + std::to_string(count));
  return count;
}

Value Strings(Reader& reader, uint32_t unit_size, const Limits& limits,
              const std::string& field, bool set) {
  const int32_t count = Count(reader, limits.max_array_elements);
  for (int32_t i = 0; i < count; ++i) {
    reader.field(field + "[" + std::to_string(i) + "]");
    (void)String(reader, unit_size, limits);
  }
  // ForStringSet.unparcel returns Collections.emptySet() for a null encoding.
  return set ? Object(true, std::max(count, 0)) : Object(count >= 0, count);
}

Value PrimitiveArray(Reader& reader, uint32_t element_size, uint32_t maximum) {
  const int32_t count = Count(reader, maximum);
  if (count < 0) return Object(false);
  const int64_t bytes = int64_t{count} * element_size;
  Skip(reader, (bytes + 3) & ~int64_t{3});
  return Object(true, count);
}

Value Bundle(Reader& reader, uint32_t flags, const Limits& limits) {
  const int32_t bytes = Read32(reader);
  if (bytes == -1) return Object(false);
  if (bytes == 0) return Object(true, 0);
  if (bytes < 0 || (bytes & 3) != 0 || static_cast<uint32_t>(bytes) > limits.max_blob_bytes)
    reader.fail("invalid Bundle length " + std::to_string(bytes));
  const int32_t magic = Read32(reader);
  if (magic != 0x4c444e42 && magic != 0x4c444e44) reader.fail("invalid Bundle magic");
  Skip(reader, bytes);
  if (flags & kBundleHasIntent) (void)Boolean(reader);
  return Object(true, bytes);
}

}  // namespace backend::android17::os::detail::parcel_wire
