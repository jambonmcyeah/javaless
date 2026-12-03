#pragma once

#include "javaless/backend/ndk/parcel.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace execapp::parcel_wire {

// Android framework wire semantics used by the reference executor and native
// compound helpers. All Parcel access goes through the shared NDK wrapper.
inline constexpr uint32_t kBundleHasIntent = 1;

struct Value {
  int64_t number = 0;
  int32_t length = -1;
  bool is_object = false;
  bool initialized = false;
};

struct Rect {
  int32_t left = 0;
  int32_t top = 0;
  int32_t right = 0;
  int32_t bottom = 0;
};

using Reader = jl::backend::ndk::ParcelReader;

// A failure retains only static text and scalar context. Field labels and the
// eventual diagnostic string belong to the backend execution context, never
// to the shared NDK reader. Successful reads do not allocate diagnostics.
struct Error {
  std::string_view message{};
  std::optional<int64_t> value{};
  std::optional<int32_t> length_offset{};
  std::optional<int32_t> native_status{};
  int32_t element_index = -1;
  int32_t element_start = -1;
};

template <class T>
using ReadResult = std::expected<T, Error>;

struct Limits {
  uint32_t max_steps = 65536;
  uint32_t max_array_elements = 4096;
  uint32_t max_string_units = 1024 * 1024;
  uint32_t max_blob_bytes = 1024 * 1024;
};

Value Number(int64_t number) noexcept;
Value Object(bool present, int32_t length = -1) noexcept;
std::string DescribeError(const Error& error) noexcept;
ReadResult<int32_t> Read32(Reader& reader) noexcept;
ReadResult<int64_t> Read64(Reader& reader) noexcept;
ReadResult<bool> Boolean(Reader& reader) noexcept;
ReadResult<int32_t> Count(Reader& reader, uint32_t maximum) noexcept;
ReadResult<Value> String(Reader& reader, uint32_t unit_size, const Limits& limits) noexcept;
ReadResult<Value> Strings(Reader& reader, uint32_t unit_size, const Limits& limits,
                          bool set) noexcept;
ReadResult<Value> PrimitiveArray(Reader& reader, uint32_t element_size,
                                 uint32_t maximum) noexcept;
ReadResult<Value> Bundle(Reader& reader, uint32_t flags, const Limits& limits) noexcept;
ReadResult<Value> PlainCharSequence(Reader& reader, const Limits& limits) noexcept;
ReadResult<Value> EmptyList(Reader& reader, const Limits& limits) noexcept;
ReadResult<Value> NullableBoolean(Reader& reader) noexcept;
ReadResult<Rect> Rectangle(Reader& reader) noexcept;

}  // namespace execapp::parcel_wire
