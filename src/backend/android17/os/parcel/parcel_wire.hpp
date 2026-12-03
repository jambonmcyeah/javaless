#pragma once

#include <cstdint>
#include <string>

namespace backend::android17::os::detail::parcel_wire {

// Transport helpers shared by the pre-exec oracle and generated native code.
// This file declares no bytecode interpreter, parser, or compiler API.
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

// Adapters must throw std::exception-derived failures. The core performs no
// Binder operation and never owns or retains an underlying Parcel reference.
class Reader {
 public:
  virtual ~Reader() = default;
  virtual int32_t position() const = 0;
  virtual int32_t size() const = 0;
  virtual int32_t i32() = 0;
  virtual int64_t i64() = 0;
  virtual void skipBytes(int64_t bytes) = 0;
  virtual void field(const std::string& name) = 0;
  [[noreturn]] virtual void fail(const std::string& message) const = 0;
  virtual void captureRect(const Rect&) {}
};

struct Limits {
  uint32_t max_steps = 65536;
  uint32_t max_array_elements = 4096;
  uint32_t max_string_units = 1024 * 1024;
  uint32_t max_blob_bytes = 1024 * 1024;
};

Value Number(int64_t number);
Value Object(bool present, int32_t length = -1);
void RequireBytes(Reader& reader, int64_t bytes);
int32_t Read32(Reader& reader);
int64_t Read64(Reader& reader);
bool Boolean(Reader& reader);
int32_t Count(Reader& reader, uint32_t maximum);
Value String(Reader& reader, uint32_t unit_size, const Limits& limits);
Value Strings(Reader& reader, uint32_t unit_size, const Limits& limits,
              const std::string& field, bool set);
Value PrimitiveArray(Reader& reader, uint32_t element_size, uint32_t maximum);
Value Bundle(Reader& reader, uint32_t flags, const Limits& limits);

}  // namespace backend::android17::os::detail::parcel_wire
