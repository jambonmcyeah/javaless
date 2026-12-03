#include <backend/ndk/os/parcel.hpp>

#include "ndk_host/parcel_test_support.hpp"

#include <binder/Parcel.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using backend::ndk::os::Parcel;
using backend::ndk::os::ParcelErrorCode;
using backend::ndk::os::ParcelReader;
using backend::ndk::os::ParcelResult;
using backend::ndk::os::ParcelWriter;
using testing::ndk_host::live_parcels;

int checks = 0;
int failures = 0;

void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", description);
    }
}

void require(bool condition, const char* description) noexcept {
    if (!condition) {
        std::fprintf(stderr, "Fixture failure: %s\n", description);
        std::terminate();
    }
}

void require_status(android::status_t status) noexcept {
    require(status == android::OK, "genuine AOSP Parcel operation failed");
}

void require_ok(ParcelResult<void> result) noexcept {
    if (!result) {
        std::fprintf(stderr, "Fixture wrapper failure: %.*s (native=%d, byte=%d)\n",
                     static_cast<int>(result.error().message().size()),
                     result.error().message().data(), result.error().native_status,
                     result.error().position);
        std::terminate();
    }
}

template<class T>
[[nodiscard]] T require_value(ParcelResult<T> result) noexcept {
    if (!result) {
        std::fprintf(stderr, "Fixture wrapper failure: %.*s (native=%d, byte=%d)\n",
                     static_cast<int>(result.error().message().size()),
                     result.error().message().data(), result.error().native_status,
                     result.error().position);
        std::terminate();
    }
    return std::move(*result);
}

template<class T>
void expect_error(const ParcelResult<T>& result, ParcelErrorCode code,
                  std::optional<std::int32_t> position = std::nullopt) noexcept {
    check(!result, "operation reports an expected failure");
    if (result) return;
    check(result.error().code == code, "failure retains its typed reason");
    check(!result.error().message().empty(), "failure has a nonallocating diagnostic");
    if (position) check(result.error().position == *position, "failure retains the correct cursor");
}

[[nodiscard]] core::owned<Parcel> create_parcel() noexcept { return require_value(Parcel::create()); }

[[nodiscard]] core::owned<Parcel> from_fixture(const android::Parcel& fixture) noexcept {
    return require_value(Parcel::from_bytes({fixture.data(), fixture.dataSize()}));
}

[[nodiscard]] std::vector<std::uint8_t> marshal(Parcel view) noexcept {
    const auto size = AParcel_getDataSize(view.native_handle());
    require(size >= 0, "nonnegative native size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!bytes.empty()) {
        require_status(AParcel_marshal(view.native_handle(), bytes.data(), 0, bytes.size()));
    }
    return bytes;
}

void copy_into(Parcel view, android::Parcel& oracle) noexcept {
    const auto bytes = marshal(view);
    if (!bytes.empty()) require_status(oracle.setData(bytes.data(), bytes.size()));
    oracle.setDataPosition(0);
}

void test_ownership_and_borrowing() noexcept {
    static_assert(!std::is_default_constructible_v<ParcelErrorCode>);
    static_assert(!std::is_constructible_v<ParcelErrorCode, int>);
    static_assert(!std::is_convertible_v<ParcelErrorCode, int>);
    static_assert(std::is_trivially_copyable_v<ParcelErrorCode>);
    static_assert(ParcelErrorCode::null_parcel() != ParcelErrorCode::native_failure());
    static_assert(core::Reference<Parcel>);
    static_assert(sizeof(Parcel) == sizeof(AParcel*));
    static_assert(sizeof(core::owned<Parcel>) == sizeof(AParcel*));
    static_assert(std::is_trivially_copyable_v<Parcel>);
    static_assert(std::is_trivially_destructible_v<Parcel>);
    static_assert(!std::is_copy_constructible_v<core::owned<Parcel>>);
    static_assert(!std::is_copy_assignable_v<core::owned<Parcel>>);
    static_assert(std::is_nothrow_move_constructible_v<core::owned<Parcel>>);
    static_assert(std::is_nothrow_move_assignable_v<core::owned<Parcel>>);
    static_assert(!std::is_convertible_v<core::owned<Parcel>, Parcel>);
    static_assert(std::is_trivially_copyable_v<ParcelReader>);
    static_assert(std::is_trivially_copyable_v<ParcelWriter>);
    static_assert(noexcept(Parcel::create()));
    static_assert(noexcept(Parcel::from_bytes({})));
    static_assert(noexcept(std::declval<Parcel&>().release()));
    static_assert(noexcept(std::declval<ParcelReader&>().read_i32()));
    static_assert(noexcept(std::declval<ParcelReader&>().read_i64()));
    static_assert(noexcept(std::declval<ParcelReader&>().read_bool()));
    static_assert(noexcept(std::declval<ParcelReader&>().read_float()));
    static_assert(noexcept(std::declval<ParcelReader&>().read_double()));
    static_assert(noexcept(std::declval<ParcelReader&>().read_string()));
    static_assert(noexcept(std::declval<ParcelWriter&>().write_string(std::nullopt)));

    const auto before = live_parcels();
    {
        Parcel empty;
        empty.release();
        check(empty.native_handle() == nullptr, "releasing a default-empty view is safe");
        auto first = create_parcel();
        AParcel* const address = first->native_handle();
        check(address != nullptr && live_parcels() == before + 1,
              "factory owns exactly one genuine host Parcel");
        ParcelWriter writer(first);
        require_ok(writer.write_i32(-23));
        require_ok(writer.set_position(0));
        ParcelReader reader(first);
        check(reader.native_handle() == address && writer.native_handle() == address,
              "reader and writer borrow the original object");
        check(live_parcels() == before + 1, "borrowed views do not acquire another owner");

        auto moved = std::move(first);
        check(first->native_handle() == nullptr && moved->native_handle() == address,
              "move construction transfers the sole owner");
        check(require_value(reader.read_i32()) == -23,
              "a borrow remains valid when its still-live owner moves");
        auto replacement = create_parcel();
        check(live_parcels() == before + 2, "second factory has a distinct owner");
        replacement = std::move(moved);
        check(moved->native_handle() == nullptr && replacement->native_handle() == address &&
                  live_parcels() == before + 1,
              "move assignment releases the replaced resource exactly once");
        Parcel detached = replacement.detach();
        check(detached.native_handle() == address && replacement->native_handle() == nullptr &&
                  live_parcels() == before + 1,
              "detach transfers deletion responsibility without deleting the object");
        detached.release();
        check(detached.native_handle() == nullptr && live_parcels() == before,
              "release deletes the transferred resource and invalidates its view");
        detached.release();
        check(live_parcels() == before, "repeated cleanup of an empty view is safe");
    }
    check(live_parcels() == before, "owners leave no host Parcel alive after destruction");

    {
        auto owner = create_parcel();
        {
            Parcel borrowed = owner;
            const Parcel constant_borrow = borrowed;
            auto copied_borrow = borrowed;
            check(borrowed.native_handle() == owner->native_handle() &&
                  copied_borrow.native_handle() == owner->native_handle() &&
                  constant_borrow.native_handle() == owner->native_handle(),
                  "ordinary view copies preserve only the native Parcel identity");
            ParcelReader reader(constant_borrow);
            ParcelWriter writer(borrowed);
            check(reader.size() == 0 && writer.size() == 0, "empty views expose actual zero size");
            check(live_parcels() == before + 1, "copying views does not allocate a Parcel");
        }
        check(live_parcels() == before + 1, "destroying borrowed views does not delete their owner");
    }
    check(live_parcels() == before, "borrowed-view lifetime stays subordinate to the owner");
}

void test_native_borrow() noexcept {
    static_assert(noexcept(Parcel::borrow(nullptr)));
    static_assert(std::same_as<decltype(Parcel::borrow(nullptr)), Parcel>);
    constexpr auto word_bytes = static_cast<std::int32_t>(sizeof(std::int32_t));
    const auto before = live_parcels();
    {
        const std::unique_ptr<AParcel, decltype(&AParcel_delete)> owner{AParcel_create(), AParcel_delete};
        require(owner != nullptr, "create an externally owned native Parcel");
        {
            const auto parcel = Parcel::borrow(owner.get());
            const auto copy = parcel;
            check(parcel.native_handle() == owner.get() && copy.native_handle() == owner.get(),
                  "explicit native borrows preserve the caller's exact Parcel identity");
            check(live_parcels() == before + 1, "native borrowing acquires no additional Parcel");
            require_status(AParcel_writeInt32(owner.get(), -41));
            check(parcel.position() == word_bytes, "borrow observes the native writer's cursor");
            require_ok(copy.write_i32(87));
            check(AParcel_getDataPosition(owner.get()) == word_bytes * 2 &&
                  AParcel_getDataSize(owner.get()) == word_bytes * 2,
                  "borrowed writes mutate the original native storage and cursor");
            require_status(AParcel_setDataPosition(owner.get(), 0));
            check(require_value(parcel.read_i32()) == -41, "borrowed read starts at the native cursor");
            std::int32_t tail = 0;
            require_status(AParcel_readInt32(owner.get(), &tail));
            check(tail == 87 && copy.position() == word_bytes * 2,
                  "native reads observe borrowed writes and share their cursor");
        }
        check(live_parcels() == before + 1 && AParcel_getDataPosition(owner.get()) == word_bytes * 2,
              "destroying borrowed native views leaves the external owner alive");
    }
    check(live_parcels() == before, "the external owner performs the only native deletion");
    const auto empty = Parcel::borrow(nullptr);
    check(empty.native_handle() == nullptr, "null native borrowing creates an empty view");
    expect_error(empty.read_i32(), ParcelErrorCode::null_parcel());
}

void test_null_and_import() noexcept {
    ParcelReader reader(nullptr);
    ParcelWriter writer(nullptr);
    check(reader.native_handle() == nullptr && writer.native_handle() == nullptr,
          "null borrows retain an explicit missing resource");
    expect_error(reader.read_i32(), ParcelErrorCode::null_parcel());
    expect_error(reader.read_i64(), ParcelErrorCode::null_parcel());
    expect_error(reader.read_bool(), ParcelErrorCode::null_parcel());
    expect_error(reader.read_float(), ParcelErrorCode::null_parcel());
    expect_error(reader.read_double(), ParcelErrorCode::null_parcel());
    expect_error(reader.read_string(), ParcelErrorCode::null_parcel());
    expect_error(reader.set_position(0), ParcelErrorCode::null_parcel());
    expect_error(reader.skip_bytes(0), ParcelErrorCode::null_parcel());
    expect_error(writer.write_i32(1), ParcelErrorCode::null_parcel());
    expect_error(writer.write_i64(1), ParcelErrorCode::null_parcel());
    expect_error(writer.write_bool(true), ParcelErrorCode::null_parcel());
    expect_error(writer.write_float(1), ParcelErrorCode::null_parcel());
    expect_error(writer.write_double(1), ParcelErrorCode::null_parcel());
    expect_error(writer.write_string("x"), ParcelErrorCode::null_parcel());
    expect_error(writer.set_position(0), ParcelErrorCode::null_parcel());

    auto empty = require_value(Parcel::from_bytes({}));
    ParcelReader empty_reader(empty->native_handle());
    check(empty_reader.position() == 0 && empty_reader.size() == 0,
          "empty import owns a valid empty Parcel and resets its cursor");
    expect_error(empty_reader.read_i32(), ParcelErrorCode::out_of_bounds(), 0);

    android::Parcel fixture;
    require_status(fixture.writeInt32(-12345));
    std::vector<std::uint8_t> bytes(fixture.data(), fixture.data() + fixture.dataSize());
    for (std::size_t length = 1; length < 4; ++length) {
        const auto before = live_parcels();
        expect_error(Parcel::from_bytes(std::span(bytes).first(length)), ParcelErrorCode::invalid_argument());
        check(live_parcels() == before, "rejected unaligned imports do not retain a Parcel");
    }
    auto copied = require_value(Parcel::from_bytes(bytes));
    std::fill(bytes.begin(), bytes.end(), std::uint8_t{0});
    bytes.clear();
    ParcelReader copied_reader(copied->native_handle());
    check(copied_reader.position() == 0 && require_value(copied_reader.read_i32()) == -12345,
          "import copies its input and resets the native unmarshal cursor");
}

void test_scalar_reads_and_writes() noexcept {
    constexpr std::array<std::int32_t, 5> values32{
        std::numeric_limits<std::int32_t>::min(), -1, 0, 1, std::numeric_limits<std::int32_t>::max()};
    constexpr std::array<std::int64_t, 5> values64{
        std::numeric_limits<std::int64_t>::min(), -1, 0, 1, std::numeric_limits<std::int64_t>::max()};
    constexpr std::array<float, 5> floats{0.0F, -0.0F, -13.25F, 19.5F,
                                         std::numeric_limits<float>::infinity()};
    constexpr std::array<double, 5> doubles{0.0, -0.0, -1.0e90, 27.125,
                                           std::numeric_limits<double>::infinity()};

    android::Parcel fixture;
    for (auto value : values32) require_status(fixture.writeInt32(value));
    for (auto value : values64) require_status(fixture.writeInt64(value));
    for (auto value : floats) require_status(fixture.writeFloat(value));
    for (auto value : doubles) require_status(fixture.writeDouble(value));
    for (auto value : {-7, 0, 2}) require_status(fixture.writeInt32(value));
    auto imported = from_fixture(fixture);
    ParcelReader reader(imported->native_handle());
    for (auto value : values32) check(require_value(reader.read_i32()) == value, "AOSP int32 writer feeds shared reader");
    for (auto value : values64) check(require_value(reader.read_i64()) == value, "AOSP int64 writer feeds shared reader");
    for (auto value : floats) {
        check(std::bit_cast<std::uint32_t>(require_value(reader.read_float())) == std::bit_cast<std::uint32_t>(value),
              "float reader preserves genuine wire bits including signed zero");
    }
    for (auto value : doubles) {
        check(std::bit_cast<std::uint64_t>(require_value(reader.read_double())) == std::bit_cast<std::uint64_t>(value),
              "double reader preserves genuine wire bits including signed zero");
    }
    for (auto value : {-7, 0, 2}) {
        check(require_value(reader.read_bool()) == (value != 0), "Boolean reader retains public NDK nonzero semantics");
    }
    check(reader.position() == reader.size(), "scalar reads consume exactly the genuine wire size");

    auto output = create_parcel();
    ParcelWriter writer(output->native_handle());
    for (auto value : values32) require_ok(writer.write_i32(value));
    for (auto value : values64) require_ok(writer.write_i64(value));
    for (auto value : floats) require_ok(writer.write_float(value));
    for (auto value : doubles) require_ok(writer.write_double(value));
    require_ok(writer.write_bool(false));
    require_ok(writer.write_bool(true));
    android::Parcel oracle;
    copy_into(output, oracle);
    for (auto value : values32) {
        std::int32_t actual = 0;
        require_status(oracle.readInt32(&actual));
        check(actual == value, "shared int32 writer feeds genuine AOSP reader");
    }
    for (auto value : values64) {
        std::int64_t actual = 0;
        require_status(oracle.readInt64(&actual));
        check(actual == value, "shared int64 writer feeds genuine AOSP reader");
    }
    for (auto value : floats) {
        float actual = 0;
        require_status(oracle.readFloat(&actual));
        check(std::bit_cast<std::uint32_t>(actual) == std::bit_cast<std::uint32_t>(value),
              "shared float writer preserves native encoding");
    }
    for (auto value : doubles) {
        double actual = 0;
        require_status(oracle.readDouble(&actual));
        check(std::bit_cast<std::uint64_t>(actual) == std::bit_cast<std::uint64_t>(value),
              "shared double writer preserves native encoding");
    }
    for (auto value : {0, 1}) {
        std::int32_t actual = -1;
        require_status(oracle.readInt32(&actual));
        check(actual == value, "shared Boolean writer emits genuine zero/one int32 representation");
    }
    check(oracle.dataPosition() == oracle.dataSize(), "native oracle consumes the whole shared output");
}

void test_cursor_and_truncation() noexcept {
    android::Parcel fixture;
    require_status(fixture.writeInt64(std::numeric_limits<std::int64_t>::min() + 23));
    require_status(fixture.writeInt64(std::numeric_limits<std::int64_t>::max() - 71));
    auto owner = from_fixture(fixture);
    ParcelReader reader(owner->native_handle());
    require_ok(reader.set_position(1));
    fixture.setDataPosition(1);
    std::int32_t oracle32 = 0;
    require_status(fixture.readInt32(&oracle32));
    check(require_value(reader.read_i32()) == oracle32 && reader.position() == 5,
          "unaligned int32 uses genuine memcpy-based Parcel semantics");
    require_ok(reader.set_position(1));
    fixture.setDataPosition(1);
    std::int64_t oracle64 = 0;
    require_status(fixture.readInt64(&oracle64));
    check(require_value(reader.read_i64()) == oracle64 && reader.position() == 9,
          "unaligned int64 uses genuine memcpy-based Parcel semantics");

    for (std::int32_t remaining = 0; remaining < 4; ++remaining) {
        const auto start = reader.size() - remaining;
        require_ok(reader.set_position(start));
        expect_error(reader.read_i32(), ParcelErrorCode::out_of_bounds(), start);
        check(reader.position() == start, "truncated int32 is rejected before advancing the native cursor");
    }
    for (std::int32_t remaining = 0; remaining < 8; ++remaining) {
        const auto start = reader.size() - remaining;
        require_ok(reader.set_position(start));
        expect_error(reader.read_i64(), ParcelErrorCode::out_of_bounds(), start);
        check(reader.position() == start, "truncated int64 is rejected before advancing the native cursor");
    }
    require_ok(reader.set_position(4));
    check(!reader.set_position(-1) && reader.position() == 4, "negative reader seek is bounded without moving");
    expect_error(reader.set_position(reader.size() + 1), ParcelErrorCode::out_of_bounds(), 4);
    check(!reader.skip_bytes(-1) && reader.position() == 4, "negative skip is rejected without moving");
    expect_error(reader.skip_bytes(std::numeric_limits<std::int64_t>::max()), ParcelErrorCode::out_of_bounds(), 4);
    require_ok(reader.skip_bytes(reader.size() - reader.position()));
    require_ok(reader.skip_bytes(0));
    check(reader.position() == reader.size(), "skip to exact end and zero skip are valid");

    ParcelWriter writer(owner->native_handle());
    require_ok(writer.set_position(0));
    check(!writer.set_position(-1) && writer.position() == 0, "negative writer seek is bounded");
    expect_error(writer.set_position(writer.size() + 1), ParcelErrorCode::out_of_bounds(), 0);
    require_ok(writer.write_i64(456));
    ParcelReader overwritten(owner->native_handle());
    require_ok(overwritten.set_position(0));
    check(require_value(overwritten.read_i64()) == 456, "same-sequence bounded overwrite uses the NDK writer");
}

void test_size_changes() noexcept {
    auto owner = create_parcel();
    ParcelWriter writer(owner->native_handle());
    require_ok(writer.write_i32(11));
    require_ok(writer.set_position(0));
    ParcelReader before_growth(owner->native_handle());
    require_ok(writer.set_position(writer.size()));
    require_ok(writer.write_i32(22));
    expect_error(before_growth.read_i32(), ParcelErrorCode::data_changed());
    expect_error(before_growth.set_position(0), ParcelErrorCode::data_changed());
    check(before_growth.size() == 4, "a borrowed reader never silently extends its original limit");
    ParcelReader after_growth(owner->native_handle());
    require_ok(after_growth.set_position(0));
    check(after_growth.size() == 8 && require_value(after_growth.read_i32()) == 11 &&
              require_value(after_growth.read_i32()) == 22,
          "a fresh borrowed view explicitly accepts the newly written data");
}

void test_nullable_and_unicode_strings() noexcept {
    struct Example { std::string_view utf8; std::u16string_view utf16; };
    constexpr std::array examples{
        Example{"", u""}, Example{"plain ASCII", u"plain ASCII"},
        Example{"Gr\xC3\xBC\xC3\x9F" "e \xE4\xB8\x96\xE7\x95\x8C \xF0\x9F\x8C\x8D", u"Gr\u00FC\u00DFe \u4E16\u754C \U0001F30D"},
        Example{std::string_view("a\0b", 3), std::u16string_view(u"a\0b", 3)},
    };
    auto owner = create_parcel();
    ParcelWriter writer(owner->native_handle());
    require_ok(writer.write_string(std::nullopt, 0));
    for (const auto& example : examples) require_ok(writer.write_string(example.utf8));
    android::Parcel oracle;
    copy_into(owner, oracle);
    std::size_t units = 100;
    check(oracle.readString16Inplace(&units) == nullptr, "null shared string is a genuine null String16");
    for (const auto& example : examples) {
        const char16_t* value = oracle.readString16Inplace(&units);
        require(value != nullptr, "oracle String16 read");
        check(std::u16string_view(value, units) == example.utf16,
              "NDK UTF-8 writer produces genuine AOSP UTF-16 wire data");
    }
    check(oracle.dataPosition() == oracle.dataSize(), "nullable and Unicode output has correct native alignment");

    android::Parcel fixture;
    require_status(fixture.writeInt32(-1));
    for (const auto& example : examples) require_status(fixture.writeString16(example.utf16.data(), example.utf16.size()));
    auto imported = from_fixture(fixture);
    ParcelReader reader(imported->native_handle());
    check(!require_value(reader.read_string(0)), "genuine null String16 reads as null optional with zero budget");
    for (const auto& example : examples) {
        auto value = require_value(reader.read_string(example.utf8.size()));
        check(value && *value == example.utf8, "genuine String16 converts to bounded UTF-8 including embedded NUL");
    }
    check(reader.position() == reader.size(), "string reader consumes the genuine padded records");
}

void test_string_failures_and_budgets() noexcept {
    auto owner = create_parcel();
    ParcelWriter writer(owner->native_handle());
    expect_error(writer.write_string("abcd", 3), ParcelErrorCode::allocation_limit(), 0);
    check(writer.position() == 0 && writer.size() == 0, "writer budget rejection emits no prefix");
    const std::array<char, 1> invalid_utf8{static_cast<char>(0xFF)};
    const auto invalid_write = writer.write_string(std::string_view(invalid_utf8.data(), invalid_utf8.size()));
    expect_error(invalid_write, ParcelErrorCode::native_failure(), 0);
    if (!invalid_write) check(invalid_write.error().native_status == STATUS_BAD_VALUE,
                              "writer preserves genuine NDK invalid-UTF8 status");
    check(writer.position() == 0 && writer.size() == 0, "native rejected UTF-8 leaves no partial string");

    android::Parcel malformed_length;
    require_status(malformed_length.writeInt32(-2));
    auto negative = from_fixture(malformed_length);
    ParcelReader negative_reader(negative->native_handle());
    expect_error(negative_reader.read_string(), ParcelErrorCode::invalid_data(), 0);
    check(negative_reader.position() == 0, "invalid negative prefix is rejected before consuming data");

    android::Parcel truncated;
    require_status(truncated.writeString16(u"abc", 3));
    auto missing_tail = require_value(Parcel::from_bytes({truncated.data(), 8}));
    ParcelReader truncated_reader(missing_tail->native_handle());
    expect_error(truncated_reader.read_string(), ParcelErrorCode::out_of_bounds(), 0);
    check(truncated_reader.position() == 0, "truncated UTF-16 is rejected before NDK can report it as null");

    android::Parcel unterminated;
    require_status(unterminated.writeString16(u"xy", 2));
    unterminated.setDataPosition(0);
    require_status(unterminated.writeInt32(1));
    auto bad_terminator = from_fixture(unterminated);
    ParcelReader bad_reader(bad_terminator->native_handle());
    const auto malformed = bad_reader.read_string();
    expect_error(malformed, ParcelErrorCode::invalid_data());
    check(bad_reader.position() == 8, "native malformed-string failure preserves the actual consumed cursor");

    android::Parcel aligned;
    require_status(aligned.writeString16(u"", 0));
    // Shift genuine writer output without asking the upstream writer itself
    // to dereference an unaligned char16_t while producing this bad fixture.
    std::vector<std::uint8_t> odd_bytes(aligned.dataSize() + 4);
    std::copy_n(aligned.data(), aligned.dataSize(), odd_bytes.begin() + 1);
    auto misaligned = require_value(Parcel::from_bytes(odd_bytes));
    ParcelReader odd_reader(misaligned->native_handle());
    require_ok(odd_reader.set_position(1));
    expect_error(odd_reader.read_string(), ParcelErrorCode::invalid_data(), 1);
    check(odd_reader.position() == 1, "odd string cursor is rejected before char16_t access");

    android::Parcel expanding;
    require_status(expanding.writeString16(u"\u00E9\u00E9", 2));
    auto unicode = from_fixture(expanding);
    ParcelReader budget_reader(unicode->native_handle());
    expect_error(budget_reader.read_string(3), ParcelErrorCode::allocation_limit());
    check(budget_reader.position() == budget_reader.size(),
          "UTF-8 allocator rejection preserves the native read's resulting cursor");
    require_ok(budget_reader.set_position(0));
    const auto exact = require_value(budget_reader.read_string(4));
    check(exact && *exact == "\xC3\xA9\xC3\xA9", "UTF-8 expansion accepts exactly the byte budget excluding NUL");
}

void test_shim_matches_ndk_edges() noexcept {
    auto owner = create_parcel();
    AParcel* const native = owner->native_handle();
    std::int32_t value = 88;
    check(AParcel_readInt32(native, &value) == STATUS_NOT_ENOUGH_DATA,
          "host scalar shim preserves genuine empty native read status");
    check(AParcel_setDataPosition(native, -1) == STATUS_BAD_VALUE,
          "host cursor shim preserves native negative-position status");
    require_status(AParcel_setDataPosition(native, 8));
    check(AParcel_getDataPosition(native) == 8 && AParcel_getDataSize(native) == 8,
          "host shim preserves permissive raw NDK cursor and reported-size behavior");
    std::array<std::uint8_t, 8> buffer{};
    check(AParcel_marshal(native, buffer.data(), 0, buffer.size()) == STATUS_BAD_VALUE,
          "native marshal uses internal buffer length rather than an inflated cursor");
    require_status(AParcel_setDataPosition(native, 0));

    android::Parcel fixture;
    require_status(fixture.writeInt32(-123));
    require_status(AParcel_unmarshal(native, fixture.data(), 3));
    check(AParcel_getDataPosition(native) == 4 && AParcel_getDataSize(native) == 4,
          "host shim preserves native unmarshal padding and its final cursor");

    require_status(AParcel_setDataPosition(native, 0));
    require_status(AParcel_writeString(native, "hello", 5));
    require_status(AParcel_setDataPosition(native, 0));
    const auto refuse = [](void*, std::int32_t, char**) noexcept { return false; };
    check(AParcel_readString(native, nullptr, refuse) == STATUS_NO_MEMORY,
          "native string allocation refusal remains a recoverable NDK status");
    require_status(AParcel_setDataPosition(native, 0));
    require_status(AParcel_writeString(native, nullptr, -1));
    require_status(AParcel_setDataPosition(native, 0));
    check(AParcel_readString(native, nullptr, refuse) == STATUS_UNEXPECTED_NULL,
          "native null-string refusal remains distinct from allocation failure");
}

void test_bounded_subframes() noexcept {
    static_assert(sizeof(ParcelReader) == 2 * sizeof(void*));
    auto owner = create_parcel();
    ParcelWriter writer{owner};
    require_ok(writer.write_i32(17));
    require_ok(writer.write_string("outside"));
    require_ok(writer.set_position(0));
    ParcelReader parent{owner};
    auto child = require_value(parent.bounded(4));
    check(child.size() == 4 && parent.size() > 4, "subframe only narrows its own upper bound");
    check(require_value(child.read_i32()) == 17, "subframe uses the genuine native cursor");
    check(parent.position() == 4, "parent and subframe share one cursor");
    expect_error(child.read_string(), ParcelErrorCode::out_of_bounds(), 4);
    expect_error(child.set_position(8), ParcelErrorCode::out_of_bounds(), 4);
    expect_error(child.bounded(8), ParcelErrorCode::out_of_bounds(), 4);
    expect_error(parent.bounded(3), ParcelErrorCode::out_of_bounds(), 4);
    check(require_value(parent.read_string()) == "outside", "parent can continue after a subframe");
    require_ok(parent.set_position(0));
    auto zero = require_value(parent.bounded(0));
    expect_error(zero.read_i32(), ParcelErrorCode::out_of_bounds(), 0);
    require_ok(writer.set_position(writer.size()));
    require_ok(writer.write_i32(29));
    expect_error(parent.read_i32(), ParcelErrorCode::data_changed());
    expect_error(child.read_i32(), ParcelErrorCode::data_changed());
    expect_error(child.bounded(4), ParcelErrorCode::data_changed());
    ParcelReader empty{nullptr};
    expect_error(empty.bounded(0), ParcelErrorCode::null_parcel(), -1);
}

} // namespace

int main() noexcept {
    test_ownership_and_borrowing();
    test_native_borrow();
    test_null_and_import();
    test_scalar_reads_and_writes();
    test_cursor_and_truncation();
    test_size_changes();
    test_nullable_and_unicode_strings();
    test_string_failures_and_budgets();
    test_shim_matches_ndk_edges();
    test_bounded_subframes();
    check(live_parcels() == 0, "complete suite releases every host Parcel owner");
    std::printf("Shared NDK Parcel wrapper: %d checks, %d failures (genuine AOSP host Parcel; no device Binder test)\n",
                checks, failures);
    return failures == 0 ? 0 : 1;
}
