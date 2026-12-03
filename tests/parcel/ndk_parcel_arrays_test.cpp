#include <javaless/backend/ndk/parcel/parcel.hpp>

#include "tests/ndk_host/parcel_test_support.hpp"
#include <binder/Parcel.h>
#include <utils/String16.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstring>
#include <exception>
#include <limits>
#include <type_traits>

namespace {

using namespace jl::backend::ndk;
int checks = 0;
int failures = 0;

void check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
}
void require(bool condition) noexcept {
    if (!condition) { std::fputs("Array test fixture failed\n", stderr); std::terminate(); }
}
void ok(android::status_t status) noexcept { require(status == android::OK); }
void ok(ParcelResult<void> result) noexcept { require(result.has_value()); }
template<class T> T take(ParcelResult<T> result) noexcept {
    if (!result) {
        std::fprintf(stderr, "Array fixture: %.*s (%d at %d)\n",
            static_cast<int>(result.error().message().size()), result.error().message().data(),
            result.error().native_status, result.error().position);
        std::terminate();
    }
    return std::move(*result);
}
template<class T> void fails(const ParcelResult<T>& result, ParcelErrorCode code,
                            std::optional<std::int32_t> position = {}) noexcept {
    check(!result, "operation fails instead of exposing partial success");
    if (result) return;
    check(result.error().code == code, "failure preserves its typed reason");
    check(!result.error().message().empty(), "failure has a diagnostic");
    if (position) check(result.error().position == *position, "failure reports the checked cursor");
}
jl::owned<Parcel> import(const android::Parcel& source) noexcept {
    return take(Parcel::from_bytes({source.data(), source.dataSize()}));
}
void export_to(Parcel source, android::Parcel& target) noexcept {
    const auto size = AParcel_getDataSize(source.native_handle());
    require(size >= 0);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!bytes.empty()) ok(AParcel_marshal(source.native_handle(), bytes.data(), 0, bytes.size()));
    ok(target.setData(bytes.data(), bytes.size()));
    target.setDataPosition(0);
}

template<class T> android::status_t oracle_write(android::Parcel& parcel,
    const std::optional<std::vector<T>>& value) noexcept {
    if constexpr (std::same_as<T, std::int8_t>) return parcel.writeByteVector(value);
    else if constexpr (std::same_as<T, std::int32_t>) return parcel.writeInt32Vector(value);
    else if constexpr (std::same_as<T, std::int64_t>) return parcel.writeInt64Vector(value);
    else if constexpr (std::same_as<T, float>) return parcel.writeFloatVector(value);
    else return parcel.writeDoubleVector(value);
}
template<class T> android::status_t oracle_read(const android::Parcel& parcel,
    std::optional<std::vector<T>>& value) noexcept {
    if constexpr (std::same_as<T, std::int8_t>) return parcel.readByteVector(&value);
    else if constexpr (std::same_as<T, std::int32_t>) return parcel.readInt32Vector(&value);
    else if constexpr (std::same_as<T, std::int64_t>) return parcel.readInt64Vector(&value);
    else if constexpr (std::same_as<T, float>) return parcel.readFloatVector(&value);
    else return parcel.readDoubleVector(&value);
}
template<class T> bool same_bits(const std::optional<std::vector<T>>& a,
                               const std::optional<std::vector<T>>& b) noexcept {
    if (a.has_value() != b.has_value()) return false;
    if (!a) return true;
    return a->size() == b->size() && (a->empty() ||
        std::memcmp(a->data(), b->data(), a->size() * sizeof(T)) == 0);
}

template<class T, auto Read, auto Write>
void numeric_arrays(const std::vector<T>& values) noexcept {
    for (const auto& expected : std::array<std::optional<std::vector<T>>, 3>{
             std::nullopt, std::vector<T>{}, values}) {
        android::Parcel fixture;
        ok(oracle_write(fixture, expected));
        auto owner = import(fixture);
        ParcelReader reader{owner};
        check(same_bits(take((reader.*Read)(32)), expected), "AOSP writer to checked NDK array reader");
        check(reader.position() == reader.size(), "numeric reader consumes exact padded wire size");
        auto output = take(Parcel::create());
        ParcelWriter writer{output};
        const std::optional<std::span<const T>> view = expected
            ? std::optional{std::span<const T>{*expected}} : std::nullopt;
        ok((writer.*Write)(view, 32));
        android::Parcel oracle;
        export_to(output, oracle);
        std::optional<std::vector<T>> decoded;
        ok(oracle_read(oracle, decoded));
        check(same_bits(decoded, expected), "checked NDK writer to AOSP array reader preserves bits");
        check(oracle.dataSize() == fixture.dataSize() &&
              std::memcmp(oracle.data(), fixture.data(), fixture.dataSize()) == 0,
              "array wire bytes match genuine AOSP including padding");
    }
    android::Parcel fixture;
    ok(oracle_write(fixture, std::optional{values}));
    auto owner = import(fixture);
    ParcelReader parent{owner};
    for (std::int32_t end = 0; end < parent.size(); ++end) {
        ok(parent.set_position(0));
        auto child = take(parent.bounded(end));
        fails((child.*Read)(32), ParcelErrorCode::out_of_bounds(), 0);
        check(parent.position() == 0, "truncated array preflight leaves shared cursor unchanged");
    }
    auto exact = take(parent.bounded(parent.size()));
    check(same_bits(take((exact.*Read)(32)), std::optional{values}), "exact array bound succeeds");
    ok(parent.set_position(0));
    fails((parent.*Read)(values.size() - 1), ParcelErrorCode::allocation_limit(), 0);
    auto output = take(Parcel::create());
    ParcelWriter writer{output};
    fails((writer.*Write)(std::span<const T>{values}, values.size() - 1),
          ParcelErrorCode::allocation_limit(), 0);
    check(writer.size() == 0, "writer count limit fails before writing the prefix");
    ok((writer.*Write)(std::span<const T>{}, 0));
    ok(writer.set_position(0));
    ParcelReader empty{output};
    check(take((empty.*Read)(0)) == std::vector<T>{}, "zero budget permits an empty nonnull array");
    for (const auto length : {-2, std::numeric_limits<std::int32_t>::min(),
                             std::numeric_limits<std::int32_t>::max(), 1}) {
        android::Parcel malformed;
        ok(malformed.writeInt32(length));
        auto invalid = import(malformed);
        ParcelReader input{invalid};
        fails((input.*Read)(std::numeric_limits<std::size_t>::max()),
              length < -1 ? ParcelErrorCode::invalid_data() : ParcelErrorCode::out_of_bounds(), 0);
    }
}

using Strings = std::optional<std::vector<std::optional<std::string>>>;
using NativeStrings = std::optional<std::vector<std::optional<android::String16>>>;
NativeStrings native_strings(const Strings& strings) noexcept {
    if (!strings) return std::nullopt;
    NativeStrings result{std::in_place};
    for (const auto& text : *strings)
        result->push_back(text ? std::optional{android::String16{text->data(), text->size()}} : std::nullopt);
    return result;
}
void string_arrays() noexcept {
    const Strings samples = std::vector<std::optional<std::string>>{
        std::nullopt, "", "ASCII", "\xc3\xa9\xf0\x9f\x8e\xb5", std::string{"a\0b", 3}};
    for (const auto& expected : std::array<Strings, 3>{std::nullopt,
             std::vector<std::optional<std::string>>{}, samples}) {
        android::Parcel fixture;
        ok(fixture.writeString16Vector(native_strings(expected)));
        auto owner = import(fixture);
        ParcelReader input{owner};
        check(take(input.read_string_array()) == expected, "native string arrays preserve null, empty, Unicode and embedded NUL");
        check(input.position() == input.size(), "string array consumes its exact extent");
        auto output = take(Parcel::create());
        ParcelWriter writer{output};
        std::vector<std::optional<std::string_view>> views;
        if (expected) for (const auto& text : *expected)
            views.push_back(text ? std::optional{text->empty() ? std::string_view{} : std::string_view{*text}} : std::nullopt);
        ok(writer.write_string_array(expected ? std::optional{std::span<const std::optional<std::string_view>>{views}} : std::nullopt));
        android::Parcel oracle;
        export_to(output, oracle);
        NativeStrings decoded;
        ok(oracle.readString16Vector(&decoded));
        check(decoded == native_strings(expected), "native AOSP reader accepts checked string array writes");
        check(oracle.dataSize() == fixture.dataSize() &&
              std::memcmp(oracle.data(), fixture.data(), fixture.dataSize()) == 0, "string array encoding equals native AOSP");
    }
    android::Parcel fixture;
    const Strings accents = std::vector<std::optional<std::string>>{"\xc3\xa9\xc3\xa9", "\xc3\xa9\xc3\xa9"};
    ok(fixture.writeString16Vector(native_strings(accents)));
    auto owner = import(fixture);
    ParcelReader input{owner};
    check(take(input.read_string_array(2, 4, 8)) == accents, "UTF-8 budgets exclude only terminators");
    for (const auto limits : std::array<std::array<std::size_t, 3>, 3>{{{1, 4, 8}, {2, 3, 8}, {2, 4, 7}}}) {
        ok(input.set_position(0));
        const auto result = input.read_string_array(limits[0], limits[1], limits[2]);
        fails(result, ParcelErrorCode::allocation_limit());
        if (!result) check(result.error().position == input.position(), "budget failure reports actual native cursor");
    }
    for (std::int32_t end = 0; end < input.size(); ++end) {
        ok(input.set_position(0));
        auto child = take(input.bounded(end));
        fails(child.read_string_array(), ParcelErrorCode::out_of_bounds());
        check(child.position() <= end, "string payload cannot cross a tighter outer bound");
    }
    auto output = take(Parcel::create());
    ParcelWriter writer{output};
    const std::array<std::optional<std::string_view>, 2> views{"\xc3\xa9\xc3\xa9", "\xc3\xa9\xc3\xa9"};
    fails(writer.write_string_array(views, 2, 4, 7), ParcelErrorCode::allocation_limit(), 0);
    check(writer.size() == 0, "aggregate writer budget rejects before any prefix");
    ok(writer.write_string_array(std::nullopt, 0, 0, 0));
    ok(writer.set_position(0));
    ParcelReader null_array{output};
    check(!take(null_array.read_string_array(0, 0, 0)), "null string array needs no allocation budget");
}

void malformed_strings_and_bounds() noexcept {
    for (const auto units : {-2, 1, std::numeric_limits<std::int32_t>::max()}) {
        android::Parcel malformed;
        ok(malformed.writeInt32(1));
        ok(malformed.writeInt32(units));
        if (units == 1) ok(malformed.writeInt32(0x00580061)); // 'a' followed by a non-NUL UTF-16 terminator.
        auto owner = import(malformed);
        ParcelReader reader{owner};
        fails(reader.read_string_array(), units == std::numeric_limits<std::int32_t>::max()
            ? ParcelErrorCode::out_of_bounds() : ParcelErrorCode::invalid_data());
    }
    android::Parcel fixture;
    ok(fixture.writeString16Vector(native_strings(Strings{std::vector<std::optional<std::string>>{"a"}})));
    std::vector<std::uint8_t> shifted((fixture.dataSize() + 4) & ~std::size_t{3});
    std::copy_n(fixture.data(), fixture.dataSize(), shifted.begin() + 1);
    auto odd = take(Parcel::from_bytes(shifted));
    ok(AParcel_setDataPosition(odd->native_handle(), 1));
    ParcelReader reader{odd};
    fails(reader.read_string_array(), ParcelErrorCode::invalid_data(), 5);
    ParcelWriter writer{odd};
    ok(writer.set_position(1));
    fails(writer.write_string_array(std::nullopt), ParcelErrorCode::invalid_argument(), 1);

    android::Parcel ints;
    ok(ints.writeInt32Vector(std::vector<std::int32_t>{1, 2, 3}));
    auto owner = import(ints);
    ParcelReader parent{owner};
    auto child = take(parent.bounded(12));
    auto nested = take(child.bounded(8));
    fails(nested.bounded(12), ParcelErrorCode::out_of_bounds(), 0);
    fails(parent.bounded(-1), ParcelErrorCode::out_of_bounds(), 0);
    check(parent.position() == 0, "rejected bounds do not move the shared cursor");
    ok(parent.set_position(12));
    fails(nested.read_i32(), ParcelErrorCode::out_of_bounds(), 12);
    ok(parent.set_position(4));
    check(take(nested.read_i32()) == 1, "parent can restore a nested reader's valid shared cursor");
    ok(nested.set_position(0));
    check(take(nested.read_i32()) == 3, "subframe is an upper bound, not a lower-bound slice");
    const std::array<std::uint8_t, 8> replacement{};
    ok(AParcel_unmarshal(owner->native_handle(), replacement.data(), replacement.size()));
    check(AParcel_getDataSize(owner->native_handle()) == nested.size(), "fixture shrinks to exactly the child limit");
    fails(nested.read_i32(), ParcelErrorCode::data_changed());
    fails(child.bounded(8), ParcelErrorCode::data_changed());
    fails(parent.read_i32_array(), ParcelErrorCode::data_changed());
    ParcelReader null_reader{nullptr};
    fails(null_reader.read_byte_array(), ParcelErrorCode::null_parcel(), -1);
    ParcelWriter null_writer{nullptr};
    fails(null_writer.write_string_array(std::nullopt), ParcelErrorCode::null_parcel(), -1);
}

} // namespace

int main() noexcept {
    numeric_arrays<std::int8_t, &ParcelReader::read_byte_array, &ParcelWriter::write_byte_array>({-128, 0, 127});
    numeric_arrays<std::int32_t, &ParcelReader::read_i32_array, &ParcelWriter::write_i32_array>({INT32_MIN, 0, INT32_MAX});
    numeric_arrays<std::int64_t, &ParcelReader::read_i64_array, &ParcelWriter::write_i64_array>({INT64_MIN, 0, INT64_MAX});
    numeric_arrays<float, &ParcelReader::read_float_array, &ParcelWriter::write_float_array>(
        {-0.0F, std::numeric_limits<float>::infinity(), std::bit_cast<float>(std::uint32_t{0x7fc01234})});
    numeric_arrays<double, &ParcelReader::read_double_array, &ParcelWriter::write_double_array>(
        {-0.0, -std::numeric_limits<double>::infinity(), std::bit_cast<double>(std::uint64_t{0x7ff8123456789abc})});
    string_arrays();
    malformed_strings_and_bounds();
    check(jl::testing::ndk_host::live_parcels() == 0, "all array fixture owners are released exactly once");
    std::printf("NDK Parcel arrays: %d checks, %d failures (genuine AOSP host Parcel; no device test)\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
