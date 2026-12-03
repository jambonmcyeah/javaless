#pragma once

#include "backend/android17/os/parcel/parcel_program.hpp"
#include "backend/android17/os/parcel/readers/owned_parcel_reader.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace backend::android17::os::detail {

// Legacy exception-protocol adapter for the existing pre-exec interpreter.
// Its throwing constructor/virtuals are retained compatibility debt; new code
// uses OwnedParcelReader's noexcept/expected API. Neither accepts platform-owned
// Parcel/AParcel objects. Incoming transactions keep their NDK-backed adapter.
// The existing interpreter still skips bounded string payloads; direct users of
// OwnedParcelReader can opt into its AOSP terminator-validating string operation.
class ParcelMemoryReader final : public parcel_program::Reader {
public:
    explicit ParcelMemoryReader(const std::vector<std::uint8_t>& bytes);
    ~ParcelMemoryReader() override;
    ParcelMemoryReader(const ParcelMemoryReader&) = delete;
    ParcelMemoryReader& operator=(const ParcelMemoryReader&) = delete;
    ParcelMemoryReader(ParcelMemoryReader&& other) noexcept;
    ParcelMemoryReader& operator=(ParcelMemoryReader&& other) noexcept;

    [[nodiscard]] std::int32_t position() const noexcept override;
    [[nodiscard]] std::int32_t size() const noexcept override;
    std::int32_t i32() override;
    std::int64_t i64() override;
    void skipBytes(std::int64_t count) override;
    void field(const std::string& name) override;
    // Retained legacy failure protocol; new callers use OwnedParcelReader.
    [[noreturn]] void fail(const std::string& message) const override {
        throw std::runtime_error(message + " at sample byte " + std::to_string(position()) +
                                 (field_.empty() ? "" : " [field=" + field_ + "]"));
    }
    void captureRect(const parcel_program::Rect& rect) override;

    parcel_program::Rect bounds;
    bool has_bounds = false;

private:
    OwnedParcelReader reader_;
    std::string field_;
};

}  // namespace backend::android17::os::detail
