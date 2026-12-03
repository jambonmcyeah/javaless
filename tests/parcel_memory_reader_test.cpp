#include "backend/android17/os/parcel/readers/owned_parcel_reader.hpp"
#include "backend/android17/os/parcel/readers/parcel_memory_reader.hpp"

#include <binder/Parcel.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <limits>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using backend::android17::os::detail::OwnedParcelReader;
using backend::android17::os::detail::ParcelReadErrorCode;
int checks = 0;
int failures = 0;

void check(bool condition, std::string_view description) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %.*s\n", static_cast<int>(description.size()), description.data());
    }
}

void require_status(android::status_t status) noexcept {
    if (status != android::OK) {
        std::fprintf(stderr, "real Parcel fixture write failed: %d\n", status);
        std::terminate();
    }
}

// Use genuine AOSP writers for every scalar/string fixture. Malformed fixtures
// below truncate or misalign that output, or corrupt a terminator only.
std::vector<std::uint8_t> copy_bytes(const android::Parcel& parcel) noexcept {
    if (parcel.dataSize() == 0) return {};
    return {parcel.data(), parcel.data() + parcel.dataSize()};
}

OwnedParcelReader make_reader(std::span<const std::uint8_t> bytes) noexcept {
    auto result = OwnedParcelReader::from_bytes(bytes);
    if (!result) {
        std::fputs("fixture cannot create an owned sample\n", stderr);
        std::terminate();
    }
    return std::move(*result);
}

template <class Value>
void expect_error(const backend::android17::os::detail::ParcelReadResult<Value>& result, ParcelReadErrorCode code,
                  std::int32_t position) noexcept {
    check(!result, "malformed input returns an expected failure");
    if (!result) {
        check(result.error().code == code, "failure retains its typed operation/reason");
        check(result.error().byte_position == position, "failure retains its exact byte position");
        check(!result.error().message().empty(), "failure exposes static diagnostic text");
    }
}

void test_expected_ownership() noexcept {
    static_assert(noexcept(OwnedParcelReader::from_bytes({})));
    static_assert(noexcept(std::declval<OwnedParcelReader&>().read_i32()));
    static_assert(noexcept(std::declval<OwnedParcelReader&>().read_i64()));
    static_assert(noexcept(std::declval<OwnedParcelReader&>().skip_bytes(0)));
    static_assert(noexcept(std::declval<OwnedParcelReader&>().read_string_payload(1, 0)));
    static_assert(std::is_nothrow_move_constructible_v<OwnedParcelReader>);
    static_assert(std::is_nothrow_move_assignable_v<OwnedParcelReader>);
    static_assert(std::is_trivially_copyable_v<backend::android17::os::detail::ParcelReadError>);
    static_assert(!std::is_copy_constructible_v<OwnedParcelReader>);

    OwnedParcelReader missing;
    check(!missing.valid() && missing.size() == 0 && missing.position() == 0,
          "uninitialized reader has no owned storage");
    expect_error(missing.read_i32(), ParcelReadErrorCode::missing_owner, 0);
    expect_error(missing.skip_bytes(0), ParcelReadErrorCode::missing_owner, 0);
    auto empty = make_reader({});
    check(empty.valid() && empty.size() == 0 && empty.skip_bytes(0),
          "owned empty sample remains distinct from missing storage");
    expect_error(empty.read_i64(), ParcelReadErrorCode::truncated_scalar, 0);

    auto owned = []() noexcept {
        android::Parcel parcel;
        require_status(parcel.writeInt32(std::numeric_limits<std::int32_t>::min()));
        require_status(parcel.writeInt64(std::numeric_limits<std::int64_t>::max()));
        auto bytes = copy_bytes(parcel);
        auto reader = make_reader(bytes);
        std::ranges::fill(bytes, std::uint8_t{0xff});
        parcel.setDataPosition(0);
        require_status(parcel.writeInt32(17));
        return reader;
    }();
    check(owned.size() == 12 && owned.position() == 0, "owned sample survives source destruction");
    const auto first = owned.read_i32();
    check(first && *first == std::numeric_limits<std::int32_t>::min(),
          "scalar survives mutations to both source buffers");
    OwnedParcelReader moved(std::move(owned));
    check(moved.position() == 4 && moved.size() == 12 && !owned.valid(),
          "move construction transfers storage and cursor");
    expect_error(owned.read_i32(), ParcelReadErrorCode::missing_owner, 0);
    auto assigned = make_reader({});
    assigned = std::move(moved);
    check(assigned.position() == 4 && assigned.size() == 12 && !moved.valid(),
          "move assignment replaces old storage and transfers the cursor");
    const auto second = assigned.read_i64();
    check(second && *second == std::numeric_limits<std::int64_t>::max(),
          "int64 remains intact through both ownership transfers");
    expect_error(assigned.read_i32(), ParcelReadErrorCode::truncated_scalar, 12);

    const std::vector<std::uint8_t> oversized(16U * 1024U * 1024U + 1U);
    expect_error(OwnedParcelReader::from_bytes(oversized), ParcelReadErrorCode::sample_too_large, 0);
}

void test_scalar_and_cursor_bounds() noexcept {
    android::Parcel parcel32;
    require_status(parcel32.writeInt32(std::numeric_limits<std::int32_t>::max()));
    const auto bytes32 = copy_bytes(parcel32);
    for (std::size_t length = 0; length < bytes32.size(); ++length) {
        auto reader = make_reader(std::span(bytes32).first(length));
        expect_error(reader.read_i32(), ParcelReadErrorCode::truncated_scalar, 0);
        check(reader.position() == 0, "truncated int32 does not advance the cursor");
    }
    android::Parcel parcel64;
    require_status(parcel64.writeInt32(73));
    require_status(parcel64.writeInt64(std::numeric_limits<std::int64_t>::min()));
    const auto bytes64 = copy_bytes(parcel64);
    for (std::size_t length = 4; length < bytes64.size(); ++length) {
        auto reader = make_reader(std::span(bytes64).first(length));
        const auto prefix = reader.read_i32();
        check(prefix && *prefix == 73, "valid prefix remains readable before a truncated int64");
        expect_error(reader.read_i64(), ParcelReadErrorCode::truncated_scalar, 4);
        check(reader.position() == 4, "truncated int64 retains the preceding field boundary");
    }
    auto complete = make_reader(bytes64);
    check(complete.skip_bytes(4).has_value(), "bounded skip reaches a real int64");
    const auto minimum = complete.read_i64();
    check(minimum && *minimum == std::numeric_limits<std::int64_t>::min(),
          "signed int64 minimum is decoded by AOSP");

    auto bounded = make_reader(bytes32);
    for (const auto count : std::array<std::int64_t, 3>{-1, std::numeric_limits<std::int64_t>::max(), 5}) {
        expect_error(bounded.skip_bytes(count), ParcelReadErrorCode::truncated_field, 0);
        check(bounded.position() == 0, "invalid cursor request is rejected before AOSP setDataPosition");
    }
    check(bounded.skip_bytes(4).has_value() && bounded.skip_bytes(0).has_value(),
          "exact end and a zero-byte skip are valid positions");
    expect_error(bounded.skip_bytes(1), ParcelReadErrorCode::truncated_field, 4);
    expect_error(bounded.read_i64(), ParcelReadErrorCode::truncated_scalar, 4);
    auto unaligned_bytes = bytes32;
    unaligned_bytes.insert(unaligned_bytes.begin(), 0);
    auto unaligned = make_reader(unaligned_bytes);
    check(unaligned.skip_bytes(1).has_value(), "scalar alignment fixture reaches its odd cursor");
    const auto value = unaligned.read_i32();
    check(value && *value == std::numeric_limits<std::int32_t>::max() && unaligned.position() == 5,
          "AOSP memcpy-based scalar access safely handles an odd cursor");
}

void test_valid_strings() noexcept {
    android::Parcel parcel;
    require_status(parcel.writeString8(nullptr, 0));
    require_status(parcel.writeString8("", 0));
    constexpr std::string_view utf8 = "A\xc3\xa9";
    require_status(parcel.writeString8(utf8.data(), utf8.size()));
    require_status(parcel.writeString16(nullptr, 0));
    require_status(parcel.writeString16(u"", 0));
    constexpr std::u16string_view utf16 = u"A\u03c0\U0001f680";
    require_status(parcel.writeString16(utf16.data(), utf16.size()));
    require_status(parcel.writeInt32(123));
    auto reader = make_reader(copy_bytes(parcel));
    const std::array<std::pair<std::uint32_t, std::int32_t>, 6> cases{{
        {1, -1}, {1, 0}, {1, static_cast<std::int32_t>(utf8.size())},
        {2, -1}, {2, 0}, {2, static_cast<std::int32_t>(utf16.size())},
    }};
    for (const auto& [width, units] : cases) {
        const auto length = reader.read_i32();
        check(length && *length == units, "AOSP preserves null, empty and Unicode string lengths");
        if (!length) return;
        if (*length >= 0) {
            check(reader.read_string_payload(width, *length).has_value(),
                  "bounded in-place string accessor accepts genuine AOSP terminators");
        }
    }
    const auto suffix = reader.read_i32();
    check(suffix && *suffix == 123 && reader.position() == reader.size(),
          "all string padding is consumed exactly before the next scalar");
}

void test_string_failures() noexcept {
    for (const std::uint32_t width : {1U, 2U}) {
        android::Parcel parcel;
        require_status(width == 1 ? parcel.writeString8("xy", 2) : parcel.writeString16(u"xy", 2));
        const auto bytes = copy_bytes(parcel);
        for (std::size_t length = 0; length < bytes.size(); ++length) {
            auto reader = make_reader(std::span(bytes).first(length));
            const auto units = reader.read_i32();
            if (length < 4) {
                expect_error(units, ParcelReadErrorCode::truncated_scalar, 0);
            } else {
                check(units && *units == 2, "truncated string body preserves the valid length prefix");
                if (!units) continue;
                expect_error(reader.read_string_payload(width, *units), ParcelReadErrorCode::truncated_field, 4);
                check(reader.position() == 4, "truncated string body is rejected before the in-place accessor");
            }
        }
        auto unterminated = bytes;
        unterminated.at(sizeof(std::int32_t) + 2U * width) = 1;
        auto rejected = make_reader(unterminated);
        const auto units = rejected.read_i32();
        if (!units) { check(false, "terminator corruption preserves the length prefix"); return; }
        expect_error(rejected.read_string_payload(width, *units),
                     width == 1 ? ParcelReadErrorCode::invalid_string8 : ParcelReadErrorCode::invalid_string16,
                     static_cast<std::int32_t>(bytes.size()));

        auto odd_bytes = bytes;
        odd_bytes.insert(odd_bytes.begin(), 0);
        auto odd = make_reader(odd_bytes);
        check(odd.skip_bytes(1).has_value(), "misalignment fixture reaches the odd string prefix");
        const auto odd_units = odd.read_i32();
        if (!odd_units) { check(false, "unaligned scalar length is still readable"); return; }
        if (width == 2) {
            expect_error(odd.read_string_payload(width, *odd_units), ParcelReadErrorCode::unaligned_string16, 5);
        } else {
            check(odd.read_string_payload(width, *odd_units).has_value() && odd.position() == odd.size(),
                  "String8 has no unnecessary char16 alignment restriction");
        }
    }
    android::Parcel parcel;
    require_status(parcel.writeString8("abc", 3));
    auto reader = make_reader(copy_bytes(parcel));
    expect_error(reader.read_string_payload(1, 3), ParcelReadErrorCode::missing_string_prefix, 0);
    const auto prefix = reader.read_i32();
    check(prefix && *prefix == 3, "hook misuse leaves the real prefix intact");
    expect_error(reader.read_string_payload(1, 2), ParcelReadErrorCode::inconsistent_string_prefix, 4);
    expect_error(reader.read_string_payload(0, 3), ParcelReadErrorCode::invalid_string_request, 4);
    expect_error(reader.read_string_payload(1, -1), ParcelReadErrorCode::invalid_string_request, 4);
    expect_error(reader.read_string_payload(2, std::numeric_limits<std::int32_t>::max()),
                 ParcelReadErrorCode::truncated_field, 4);
    check(reader.position() == 4, "oversized string length cannot advance or allocate payload storage");
}

void test_legacy_success_bridge() noexcept {
    android::Parcel parcel;
    require_status(parcel.writeInt32(-73));
    require_status(parcel.writeInt64(12345678901234LL));
    auto bytes = copy_bytes(parcel);
    backend::android17::os::detail::ParcelMemoryReader reader(bytes);
    std::ranges::fill(bytes, std::uint8_t{0});
    check(reader.i32() == -73, "existing interpreter adapter uses the owned AOSP scalar implementation");
    reader.field("Sample.legacy");
    reader.captureRect({-5, 7, 1080, 2400});
    backend::android17::os::detail::ParcelMemoryReader moved(std::move(reader));
    check(moved.i64() == 12345678901234LL && moved.position() == moved.size(),
          "legacy success path preserves scalar values and cursor through a move");
    check(moved.has_bounds && moved.bounds.left == -5 && moved.bounds.bottom == 2400 && !reader.has_bounds,
          "legacy success path preserves capture ownership");
}

}  // namespace

int main() noexcept {
    test_expected_ownership();
    test_scalar_and_cursor_bounds();
    test_valid_strings();
    test_string_failures();
    test_legacy_success_bridge();
    std::printf("Parcel memory reader: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
