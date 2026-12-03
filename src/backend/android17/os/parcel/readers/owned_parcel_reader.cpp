#include "backend/android17/os/parcel/readers/owned_parcel_reader.hpp"

#include <binder/Parcel.h>

#include <cstddef>
#include <utility>

namespace backend::android17::os::detail {
namespace {

constexpr std::size_t kMaxSampleBytes = 16U * 1024U * 1024U;

}  // namespace

std::string_view ParcelReadError::message() const noexcept {
    switch (code) {
        case ParcelReadErrorCode::sample_too_large: return "sample exceeds size limit";
        case ParcelReadErrorCode::missing_owner: return "sample reader no longer owns a Parcel";
        case ParcelReadErrorCode::unexpected_sample_size: return "owned Parcel has an unexpected sample size";
        case ParcelReadErrorCode::truncated_scalar: return "truncated sample scalar";
        case ParcelReadErrorCode::truncated_field: return "truncated sample field";
        case ParcelReadErrorCode::invalid_string_request: return "invalid string payload request";
        case ParcelReadErrorCode::missing_string_prefix: return "string payload has no consumed length prefix";
        case ParcelReadErrorCode::unaligned_string16: return "unaligned String16 payload";
        case ParcelReadErrorCode::inconsistent_string_prefix:
            return "string payload disagrees with its consumed length prefix";
        case ParcelReadErrorCode::invalid_string8: return "invalid String8 payload";
        case ParcelReadErrorCode::invalid_string16: return "invalid String16 payload";
        case ParcelReadErrorCode::unexpected_string_cursor:
            return "owned Parcel did not consume the expected string payload";
        case ParcelReadErrorCode::native_failure: return "owned Parcel operation failed";
    }
    return "unknown owned Parcel failure";
}

struct OwnedParcelReader::Impl {
    android::Parcel parcel;
};

OwnedParcelReader::OwnedParcelReader() noexcept = default;
OwnedParcelReader::~OwnedParcelReader() noexcept = default;
OwnedParcelReader::OwnedParcelReader(OwnedParcelReader&&) noexcept = default;
OwnedParcelReader& OwnedParcelReader::operator=(OwnedParcelReader&&) noexcept = default;

ParcelReadResult<OwnedParcelReader> OwnedParcelReader::from_bytes(
    std::span<const std::uint8_t> bytes) noexcept {
    OwnedParcelReader reader;
    if (bytes.size() > kMaxSampleBytes) {
        return std::unexpected(reader.error(ParcelReadErrorCode::sample_too_large));
    }
    reader.impl_ = std::make_unique<Impl>();
    // setData copies into this fresh Parcel, which has no object table. Avoid
    // passing a null pointer to the upstream memcpy for an empty sample.
    if (!bytes.empty()) {
        const auto status = reader.impl_->parcel.setData(bytes.data(), bytes.size());
        if (status != android::OK) {
            return std::unexpected(reader.error(ParcelReadErrorCode::native_failure, status));
        }
    }
    reader.impl_->parcel.setDataPosition(0);
    if (reader.impl_->parcel.dataSize() != bytes.size()) {
        return std::unexpected(reader.error(ParcelReadErrorCode::unexpected_sample_size));
    }
    return reader;
}

bool OwnedParcelReader::valid() const noexcept { return impl_ != nullptr; }

std::int32_t OwnedParcelReader::position() const noexcept {
    return impl_ ? static_cast<std::int32_t>(impl_->parcel.dataPosition()) : 0;
}

std::int32_t OwnedParcelReader::size() const noexcept {
    return impl_ ? static_cast<std::int32_t>(impl_->parcel.dataSize()) : 0;
}

ParcelReadError OwnedParcelReader::error(ParcelReadErrorCode code,
                                         std::int32_t native_status) const noexcept {
    return {code, position(), native_status};
}

ParcelReadResult<void> OwnedParcelReader::require_bytes(
    std::int64_t count, ParcelReadErrorCode code) const noexcept {
    if (!impl_) return std::unexpected(error(ParcelReadErrorCode::missing_owner));
    const auto current = impl_->parcel.dataPosition();
    const auto total = impl_->parcel.dataSize();
    if (count < 0 || current > total || static_cast<std::uint64_t>(count) > total - current) {
        return std::unexpected(error(code));
    }
    return {};
}

ParcelReadResult<std::int32_t> OwnedParcelReader::read_i32() noexcept {
    if (auto ready = require_bytes(sizeof(std::int32_t), ParcelReadErrorCode::truncated_scalar); !ready) {
        return std::unexpected(ready.error());
    }
    std::int32_t value = 0;
    const auto status = impl_->parcel.readInt32(&value);
    if (status != android::OK) return std::unexpected(error(ParcelReadErrorCode::native_failure, status));
    return value;
}

ParcelReadResult<std::int64_t> OwnedParcelReader::read_i64() noexcept {
    if (auto ready = require_bytes(sizeof(std::int64_t), ParcelReadErrorCode::truncated_scalar); !ready) {
        return std::unexpected(ready.error());
    }
    std::int64_t value = 0;
    const auto status = impl_->parcel.readInt64(&value);
    if (status != android::OK) return std::unexpected(error(ParcelReadErrorCode::native_failure, status));
    return value;
}

ParcelReadResult<void> OwnedParcelReader::skip_bytes(std::int64_t count) noexcept {
    if (auto ready = require_bytes(count, ParcelReadErrorCode::truncated_field); !ready) return ready;
    // AOSP setDataPosition accepts positions beyond dataSize and aborts above
    // INT32_MAX. Validate first; every owned sample is at most 16 MiB.
    auto& parcel = impl_->parcel;
    parcel.setDataPosition(parcel.dataPosition() + static_cast<std::size_t>(count));
    return {};
}

ParcelReadResult<void> OwnedParcelReader::read_string_payload(
    std::uint32_t unit_size, std::int32_t units) noexcept {
    if (!impl_) return std::unexpected(error(ParcelReadErrorCode::missing_owner));
    if ((unit_size != 1 && unit_size != 2) || units < 0) {
        return std::unexpected(error(ParcelReadErrorCode::invalid_string_request));
    }
    auto& parcel = impl_->parcel;
    const auto payload_position = parcel.dataPosition();
    if (payload_position < sizeof(std::int32_t)) {
        return std::unexpected(error(ParcelReadErrorCode::missing_string_prefix));
    }
    // AOSP's scalar accessor uses memcpy, but String16 dereferences char16_t.
    // Reject an arbitrary odd cursor before allowing that in-place load.
    if (unit_size == 2 && payload_position % alignof(char16_t) != 0) {
        return std::unexpected(error(ParcelReadErrorCode::unaligned_string16));
    }
    const std::int64_t byte_count = (std::int64_t{units} + 1) * unit_size;
    const std::int64_t aligned_bytes = (byte_count + 3) & ~std::int64_t{3};
    if (auto ready = require_bytes(aligned_bytes, ParcelReadErrorCode::truncated_field); !ready) return ready;

    const auto length_position = payload_position - sizeof(std::int32_t);
    parcel.setDataPosition(length_position);
    std::int32_t encoded_units = 0;
    const auto status = parcel.readInt32(&encoded_units);
    if (status != android::OK) return std::unexpected(error(ParcelReadErrorCode::native_failure, status));
    if (encoded_units != units) {
        return std::unexpected(error(ParcelReadErrorCode::inconsistent_string_prefix));
    }
    parcel.setDataPosition(length_position);
    std::size_t actual_units = 0;
    const bool valid = unit_size == 1 ? parcel.readString8Inplace(&actual_units) != nullptr
                                      : parcel.readString16Inplace(&actual_units) != nullptr;
    if (!valid || actual_units != static_cast<std::size_t>(units)) {
        return std::unexpected(error(unit_size == 1 ? ParcelReadErrorCode::invalid_string8
                                                   : ParcelReadErrorCode::invalid_string16));
    }
    if (parcel.dataPosition() != payload_position + static_cast<std::size_t>(aligned_bytes)) {
        return std::unexpected(error(ParcelReadErrorCode::unexpected_string_cursor));
    }
    return {};
}

}  // namespace backend::android17::os::detail
