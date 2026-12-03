#include "backend/android17/os/parcel/readers/ndk_parcel_reader.hpp"

#include <stdexcept>

namespace backend::android17::os::detail {

NdkParcelReader::NdkParcelReader(const AParcel* parcel)
    : parcel_(parcel), size_(parcel ? AParcel_getDataSize(parcel) : -1) {
    if (!parcel_) throw std::invalid_argument("native reader received a null NDK Parcel");
    if (size_ < 0 || size_ > 16 * 1024 * 1024 || position() < 0 || position() > size_)
        throw std::invalid_argument("native reader received an invalid or oversized NDK Parcel");
}

int32_t NdkParcelReader::position() const { return AParcel_getDataPosition(parcel_); }

void NdkParcelReader::check(binder_status_t status, const char* operation) const {
    if (status != STATUS_OK) fail(std::string(operation) + " status=" + std::to_string(status));
}

int32_t NdkParcelReader::i32() {
    parcel_wire::RequireBytes(*this, sizeof(int32_t));
    int32_t value = 0;
    check(AParcel_readInt32(parcel_, &value), "AParcel_readInt32");
    return value;
}

int64_t NdkParcelReader::i64() {
    parcel_wire::RequireBytes(*this, sizeof(int64_t));
    int64_t value = 0;
    check(AParcel_readInt64(parcel_, &value), "AParcel_readInt64");
    return value;
}

void NdkParcelReader::skipBytes(int64_t count) {
    parcel_wire::RequireBytes(*this, count);
    check(AParcel_setDataPosition(parcel_, position() + static_cast<int32_t>(count)), "AParcel_setDataPosition");
}

void NdkParcelReader::field(const std::string& name) {
    field_ = name;
    field_start_ = position();
}

[[noreturn]] void NdkParcelReader::fail(const std::string& message) const {
    std::string detail = message + " at Parcel byte " + std::to_string(position());
    if (!field_.empty())
        detail += " [field=" + field_ + " field_start=" + std::to_string(field_start_) + "]";
    throw std::runtime_error(detail);
}

void NdkParcelReader::captureRect(const parcel_wire::Rect& value) {
    if (has_bounds_) fail("native reader captured window bounds more than once");
    bounds_ = value;
    has_bounds_ = true;
}

}  // namespace backend::android17::os::detail
