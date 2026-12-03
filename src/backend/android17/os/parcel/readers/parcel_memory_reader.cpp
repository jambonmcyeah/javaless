#include "backend/android17/os/parcel/readers/parcel_memory_reader.hpp"

#include <utility>

namespace backend::android17::os::detail {
namespace {

// Compatibility translation for the existing throwing Reader protocol only.
// New code consumes OwnedParcelReader's expected result directly.
std::string legacy_message(const ParcelReadError& error) noexcept {
    std::string message(error.message());
    if (error.native_status != 0) message += " (status=" + std::to_string(error.native_status) + ")";
    return message;
}

}  // namespace

ParcelMemoryReader::ParcelMemoryReader(const std::vector<std::uint8_t>& bytes) {
    auto reader = OwnedParcelReader::from_bytes(bytes);
    if (!reader) fail(legacy_message(reader.error()));
    reader_ = std::move(*reader);
}

ParcelMemoryReader::~ParcelMemoryReader() = default;

ParcelMemoryReader::ParcelMemoryReader(ParcelMemoryReader&& other) noexcept
    : bounds(std::exchange(other.bounds, {})),
      has_bounds(std::exchange(other.has_bounds, false)),
      reader_(std::move(other.reader_)), field_(std::move(other.field_)) {}

ParcelMemoryReader& ParcelMemoryReader::operator=(ParcelMemoryReader&& other) noexcept {
    if (this != &other) {
        reader_ = std::move(other.reader_);
        field_ = std::move(other.field_);
        bounds = std::exchange(other.bounds, {});
        has_bounds = std::exchange(other.has_bounds, false);
    }
    return *this;
}

std::int32_t ParcelMemoryReader::position() const noexcept { return reader_.position(); }
std::int32_t ParcelMemoryReader::size() const noexcept { return reader_.size(); }

std::int32_t ParcelMemoryReader::i32() {
    const auto value = reader_.read_i32();
    if (!value) fail(legacy_message(value.error()));
    return *value;
}

std::int64_t ParcelMemoryReader::i64() {
    const auto value = reader_.read_i64();
    if (!value) fail(legacy_message(value.error()));
    return *value;
}

void ParcelMemoryReader::skipBytes(std::int64_t count) {
    const auto result = reader_.skip_bytes(count);
    if (!result) fail(legacy_message(result.error()));
}

void ParcelMemoryReader::field(const std::string& name) { field_ = name; }

void ParcelMemoryReader::captureRect(const parcel_program::Rect& rect) {
    if (!reader_.valid()) fail("sample reader no longer owns a Parcel");
    if (has_bounds) fail("Configuration program captured bounds more than once");
    bounds = rect;
    has_bounds = true;
}

}  // namespace backend::android17::os::detail
