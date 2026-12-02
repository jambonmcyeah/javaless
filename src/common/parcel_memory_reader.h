#pragma once

#include "common/parcel_program.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace execapp {

// The bootstrap's Parcel.marshall oracle contains no live Binder objects.
// Incoming Binder transactions continue to use the NDK-backed adapter.
class ParcelMemoryReader final : public parcel_program::Reader {
public:
    explicit ParcelMemoryReader(const std::vector<uint8_t>& bytes) : bytes_(bytes) {
        if (bytes.size() > 16U * 1024U * 1024U) fail("sample exceeds size limit");
    }
    int32_t position() const override { return position_; }
    int32_t size() const override { return static_cast<int32_t>(bytes_.size()); }
    int32_t i32() override {
        const uint32_t value = static_cast<uint32_t>(readUnsigned(4));
        return static_cast<int32_t>(value);
    }
    int64_t i64() override { return static_cast<int64_t>(readUnsigned(8)); }
    void skipBytes(int64_t count) override {
        if (count < 0 || count > size() - position_) fail("truncated sample field");
        position_ += static_cast<int32_t>(count);
    }
    void field(const std::string& name) override { field_ = name; }
    [[noreturn]] void fail(const std::string& message) const override {
        throw std::runtime_error(message + " at sample byte " + std::to_string(position_) +
                                 (field_.empty() ? "" : " [field=" + field_ + "]"));
    }
    void captureRect(const parcel_program::Rect& rect) override {
        if (has_bounds) fail("Configuration program captured bounds more than once");
        bounds = rect;
        has_bounds = true;
    }
    parcel_program::Rect bounds;
    bool has_bounds = false;

private:
    uint64_t readUnsigned(int32_t count) {
        if (count > size() - position_) fail("truncated sample scalar");
        uint64_t value = 0;
        for (int32_t i = 0; i < count; ++i) {
            value |= static_cast<uint64_t>(bytes_[static_cast<size_t>(position_++)]) << (i * 8);
        }
        return value;
    }
    const std::vector<uint8_t>& bytes_;
    int32_t position_ = 0;
    std::string field_;
};

}  // namespace execapp
