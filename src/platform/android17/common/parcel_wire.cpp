#include "common/parcel_wire.h"

#include <algorithm>

namespace execapp::parcel_wire {
namespace {

Error TransportError(const jl::backend::ndk::ParcelError& error) noexcept {
  return Error{.message = error.message(), .native_status = error.native_status};
}

ReadResult<void> Skip(Reader& reader, int64_t bytes) noexcept {
  return reader.skip_bytes(bytes).transform_error(TransportError);
}

}  // namespace

Value Number(int64_t number) noexcept { return Value{number, -1, false, true}; }

Value Object(bool present, int32_t length) noexcept {
  return Value{present ? 1 : 0, length, true, true};
}

std::string DescribeError(const Error& error) noexcept {
  // Unexpected allocation failure is fatal at this diagnostic boundary. Wire
  // and NDK operational failures reach this function explicitly, as values.
  std::string message(error.message);
  if (error.value) message += " " + std::to_string(*error.value);
  if (error.length_offset)
    message += " (length_offset=" + std::to_string(*error.length_offset) + ")";
  if (error.native_status)
    message += " status=" + std::to_string(*error.native_status);
  return message;
}

ReadResult<int32_t> Read32(Reader& reader) noexcept {
  return reader.read_i32().transform_error(TransportError);
}

ReadResult<int64_t> Read64(Reader& reader) noexcept {
  return reader.read_i64().transform_error(TransportError);
}

ReadResult<bool> Boolean(Reader& reader) noexcept {
  const auto value = Read32(reader);
  if (!value) return std::unexpected(value.error());
  if (*value != 0 && *value != 1)
    return std::unexpected(Error{.message = "invalid boolean/presence marker"});
  return *value != 0;
}

ReadResult<Value> String(Reader& reader, uint32_t unit_size, const Limits& limits) noexcept {
  const int32_t offset = reader.position();
  const auto units = Read32(reader);
  if (!units) return std::unexpected(units.error());
  if (*units == -1) return Object(false);
  if (*units < 0 || static_cast<uint32_t>(*units) > limits.max_string_units) {
    return std::unexpected(Error{.message = "invalid string length", .value = *units,
                                 .length_offset = offset});
  }
  // These are framework String8/String16 lengths learned from the DEX schema,
  // not the NDK's UTF-8 string API. The payload includes its terminating unit
  // and Parcel's four-byte padding, even though its contents are not retained.
  const int64_t bytes = (int64_t{*units} + 1) * unit_size;
  if (const auto skipped = Skip(reader, (bytes + 3) & ~int64_t{3}); !skipped)
    return std::unexpected(skipped.error());
  return Object(true, *units);
}

ReadResult<int32_t> Count(Reader& reader, uint32_t maximum) noexcept {
  const auto count = Read32(reader);
  if (!count) return std::unexpected(count.error());
  if (*count < -1 || (*count >= 0 && static_cast<uint32_t>(*count) > maximum))
    return std::unexpected(Error{.message = "invalid container count", .value = *count});
  return *count;
}

ReadResult<Value> Strings(Reader& reader, uint32_t unit_size, const Limits& limits,
                          bool set) noexcept {
  const auto count = Count(reader, limits.max_array_elements);
  if (!count) return std::unexpected(count.error());
  for (int32_t i = 0; i < *count; ++i) {
    const int32_t start = reader.position();
    if (const auto value = String(reader, unit_size, limits); !value) {
      Error error = value.error();
      error.element_index = i;
      error.element_start = start;
      return std::unexpected(error);
    }
  }
  // ForStringSet.unparcel returns Collections.emptySet() for a null encoding.
  return set ? Object(true, std::max(*count, 0)) : Object(*count >= 0, *count);
}

ReadResult<Value> PrimitiveArray(Reader& reader, uint32_t element_size,
                                 uint32_t maximum) noexcept {
  const auto count = Count(reader, maximum);
  if (!count) return std::unexpected(count.error());
  if (*count < 0) return Object(false);
  const int64_t bytes = int64_t{*count} * element_size;
  if (const auto skipped = Skip(reader, (bytes + 3) & ~int64_t{3}); !skipped)
    return std::unexpected(skipped.error());
  return Object(true, *count);
}

ReadResult<Value> Bundle(Reader& reader, uint32_t flags, const Limits& limits) noexcept {
  const auto bytes = Read32(reader);
  if (!bytes) return std::unexpected(bytes.error());
  if (*bytes == -1) return Object(false);
  if (*bytes == 0) return Object(true, 0);
  if (*bytes < 0 || (*bytes & 3) != 0 || static_cast<uint32_t>(*bytes) > limits.max_blob_bytes)
    return std::unexpected(Error{.message = "invalid Bundle length", .value = *bytes});
  const auto magic = Read32(reader);
  if (!magic) return std::unexpected(magic.error());
  if (*magic != 0x4c444e42 && *magic != 0x4c444e44)
    return std::unexpected(Error{.message = "invalid Bundle magic"});
  if (const auto skipped = Skip(reader, *bytes); !skipped)
    return std::unexpected(skipped.error());
  if (flags & kBundleHasIntent) {
    if (const auto marker = Boolean(reader); !marker)
      return std::unexpected(marker.error());
  }
  return Object(true, *bytes);
}

ReadResult<Value> PlainCharSequence(Reader& reader, const Limits& limits) noexcept {
  const auto kind = Read32(reader);
  if (!kind) return std::unexpected(kind.error());
  if (*kind != 1)
    return std::unexpected(Error{.message = "unsupported spanned CharSequence"});
  return String(reader, 1, limits);
}

ReadResult<Value> EmptyList(Reader& reader, const Limits& limits) noexcept {
  const auto count = Count(reader, limits.max_array_elements);
  if (!count) return std::unexpected(count.error());
  if (*count > 0) return std::unexpected(Error{.message = "unsupported nonempty list"});
  return Object(*count == 0, *count);
}

ReadResult<Value> NullableBoolean(Reader& reader) noexcept {
  const auto value = Read32(reader);
  if (!value) return std::unexpected(value.error());
  if (*value < -1 || *value > 1)
    return std::unexpected(Error{.message = "invalid nullable Boolean"});
  return Object(*value != -1);
}

ReadResult<Rect> Rectangle(Reader& reader) noexcept {
  Rect rect;
  for (int32_t* component : {&rect.left, &rect.top, &rect.right, &rect.bottom}) {
    const auto value = Read32(reader);
    if (!value) return std::unexpected(value.error());
    *component = *value;
  }
  return rect;
}

}  // namespace execapp::parcel_wire
