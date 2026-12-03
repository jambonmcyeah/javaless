#include <sdk/os/parcel.hpp>

#include "ndk_host/parcel_test_support.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <memory>
#include <type_traits>

namespace {

using Parcel = sdk::os::Parcel<>;
using Code = sdk::os::ParcelErrorCode<>;
using Error = sdk::os::ParcelError<>;
using Native = backend::ndk::os::Parcel;
using Provider = backend::DefaultBackend;

// A complete type-only component makes each negative case isolate its changed
// operation. Factories return the actual view, without unrelated reader/writer
// aliases or implementation helper types in the provider contract.
template<class View>
struct ParcelShape {
    using Error = Native::Error;
    template<class V> using Result = std::expected<V, Error>;
    void release() noexcept;
    static Result<core::owned<View>> create() noexcept;
    static Result<core::owned<View>> from_bytes(std::span<const std::uint8_t>) noexcept;
    std::int32_t position() const noexcept;
    std::int32_t size() const noexcept;
    Result<void> set_position(std::int32_t) const noexcept;
    Result<void> skip_bytes(std::int64_t) const noexcept;
    Result<std::int32_t> read_i32() const noexcept;
    Result<std::int64_t> read_i64() const noexcept;
    Result<bool> read_bool() const noexcept;
    Result<float> read_float() const noexcept;
    Result<double> read_double() const noexcept;
    Result<std::optional<std::string>> read_string(std::size_t) const noexcept;
    Result<void> write_i32(std::int32_t) const noexcept;
    Result<void> write_i64(std::int64_t) const noexcept;
    Result<void> write_bool(bool) const noexcept;
    Result<void> write_float(float) const noexcept;
    Result<void> write_double(double) const noexcept;
    Result<void> write_string(std::optional<std::string_view>, std::size_t) const noexcept;
    Result<std::optional<std::vector<std::int32_t>>> read_i32_array(std::size_t) const noexcept;
    Result<std::optional<std::vector<std::int64_t>>> read_i64_array(std::size_t) const noexcept;
    Result<std::optional<std::vector<float>>> read_float_array(std::size_t) const noexcept;
    Result<std::optional<std::vector<double>>> read_double_array(std::size_t) const noexcept;
    Result<std::optional<std::vector<std::int8_t>>> read_byte_array(std::size_t) const noexcept;
    Result<std::optional<std::vector<std::optional<std::string>>>> read_string_array(
        std::size_t, std::size_t, std::size_t) const noexcept;
    Result<void> write_i32_array(std::optional<std::span<const std::int32_t>>, std::size_t) const noexcept;
    Result<void> write_i64_array(std::optional<std::span<const std::int64_t>>, std::size_t) const noexcept;
    Result<void> write_float_array(std::optional<std::span<const float>>, std::size_t) const noexcept;
    Result<void> write_double_array(std::optional<std::span<const double>>, std::size_t) const noexcept;
    Result<void> write_byte_array(std::optional<std::span<const std::int8_t>>, std::size_t) const noexcept;
    Result<void> write_string_array(std::optional<std::span<const std::optional<std::string_view>>>,
        std::size_t, std::size_t, std::size_t) const noexcept;
};
struct CompleteParcel : ParcelShape<CompleteParcel> {};
struct MissingRead : ParcelShape<MissingRead> {
    Result<std::int32_t> read_i32() const noexcept = delete;
};
struct MissingWrite : ParcelShape<MissingWrite> {
    Result<void> write_i32(std::int32_t) const noexcept = delete;
};
struct MissingArrayRead : ParcelShape<MissingArrayRead> {
    Result<std::optional<std::vector<std::int32_t>>> read_i32_array(std::size_t) const noexcept = delete;
};
struct MissingArrayWrite : ParcelShape<MissingArrayWrite> {
    Result<void> write_i32_array(std::optional<std::span<const std::int32_t>>, std::size_t) const noexcept = delete;
};
struct MissingStringArrayRead : ParcelShape<MissingStringArrayRead> {
    Result<std::optional<std::vector<std::optional<std::string>>>> read_string_array(
        std::size_t, std::size_t, std::size_t) const noexcept = delete;
};
struct MissingStringArrayWrite : ParcelShape<MissingStringArrayWrite> {
    Result<void> write_string_array(std::optional<std::span<const std::optional<std::string_view>>>,
        std::size_t, std::size_t, std::size_t) const noexcept = delete;
};
struct WrongReadResult : ParcelShape<WrongReadResult> {
    Result<std::int64_t> read_i32() const noexcept;
};
struct WrongWriteResult : ParcelShape<WrongWriteResult> {
    Result<std::int32_t> write_i32(std::int32_t) const noexcept;
};
struct OtherError {};
struct WrongReadError : ParcelShape<WrongReadError> {
    std::expected<std::int32_t, OtherError> read_i32() const noexcept;
};
struct WrongWriteError : ParcelShape<WrongWriteError> {
    std::expected<void, OtherError> write_i32(std::int32_t) const noexcept;
};
struct WrongArrayResult : ParcelShape<WrongArrayResult> {
    Result<std::vector<std::int32_t>> read_i32_array(std::size_t) const noexcept;
};
struct ThrowingRead : ParcelShape<ThrowingRead> {
    // A potentially throwing callable tests the contract without implementing
    // a project-owned throwing function.
    using Signature = Result<std::int32_t>();
    [[maybe_unused]] inline static Signature* read_i32 = nullptr;
};
struct ThrowingWrite : ParcelShape<ThrowingWrite> {
    using Signature = Result<void>(std::int32_t);
    [[maybe_unused]] inline static Signature* write_i32 = nullptr;
};
struct ThrowingArrayRead : ParcelShape<ThrowingArrayRead> {
    using Signature = Result<std::optional<std::vector<std::int32_t>>>(std::size_t);
    [[maybe_unused]] inline static Signature* read_i32_array = nullptr;
};
struct NoParcel {};
struct InvalidParcel : Provider { using Parcel = int; };
struct OtherProvider : Provider {};

template<class View>
struct TypeProvider { using Parcel = View; };
template<class T>
concept PublicParcel = requires { typename sdk::os::Parcel<T>; };
template<class T>
concept PublicParcelErrors = requires { typename sdk::os::ParcelError<T>; typename sdk::os::ParcelErrorCode<T>; };
template<class View>
concept RejectedParcelComponent = !backend::contracts::os::Parcel<View> &&
    !backend::contracts::os::ParcelProvider<TypeProvider<View>> &&
    !PublicParcel<TypeProvider<View>> && !PublicParcelErrors<TypeProvider<View>>;

static_assert(core::Reference<CompleteParcel>);
static_assert(backend::contracts::os::Parcel<CompleteParcel>);
static_assert(PublicParcel<TypeProvider<CompleteParcel>> && PublicParcelErrors<TypeProvider<CompleteParcel>>);
static_assert(RejectedParcelComponent<MissingRead>);
static_assert(RejectedParcelComponent<MissingWrite>);
static_assert(RejectedParcelComponent<MissingArrayRead>);
static_assert(RejectedParcelComponent<MissingArrayWrite>);
static_assert(RejectedParcelComponent<MissingStringArrayRead>);
static_assert(RejectedParcelComponent<MissingStringArrayWrite>);
static_assert(RejectedParcelComponent<WrongReadResult>);
static_assert(RejectedParcelComponent<WrongWriteResult>);
static_assert(RejectedParcelComponent<WrongReadError>);
static_assert(RejectedParcelComponent<WrongWriteError>);
static_assert(RejectedParcelComponent<WrongArrayResult>);
static_assert(RejectedParcelComponent<ThrowingRead>);
static_assert(RejectedParcelComponent<ThrowingWrite>);
static_assert(RejectedParcelComponent<ThrowingArrayRead>);

template<class T>
concept ReadsArray = requires(const T& parcel) { parcel.read_int_array(); };
template<class T>
concept WritesArray = requires(const T& parcel) { parcel.write_int_array(std::nullopt); };
static_assert(ReadsArray<Parcel> && WritesArray<Parcel>);
static_assert(noexcept(std::declval<const Parcel&>().read_string_array()));
static_assert(std::same_as<decltype(std::declval<const Parcel&>().read_byte_array()),
                          std::expected<std::optional<std::vector<std::int8_t>>, Error>>);

template<class T>
concept ExposesNative = requires(T& value) { value.native_handle(); };
template<class T>
concept ExposesBackend = requires(T& value) { value.backend(); };

static_assert(backend::contracts::Backend<Provider>);
static_assert(backend::contracts::os::ParcelProvider<Provider>);
static_assert(PublicParcel<Provider> && PublicParcelErrors<Provider>);
static_assert(!backend::contracts::Backend<NoParcel>);
static_assert(!backend::contracts::os::ParcelProvider<NoParcel>);
static_assert(!backend::contracts::Backend<InvalidParcel>);
static_assert(!backend::contracts::os::ParcelProvider<int>);
static_assert(!PublicParcel<NoParcel> && !PublicParcelErrors<NoParcel>);
static_assert(!PublicParcel<InvalidParcel> && !PublicParcelErrors<InvalidParcel>);
static_assert(!PublicParcel<int> && !PublicParcelErrors<int>);
static_assert(std::same_as<Error, Native::Error>);
static_assert(std::same_as<Error, sdk::os::ParcelError<OtherProvider>>);
static_assert(std::same_as<Code, backend::ndk::os::ParcelErrorCode>);
static_assert(!std::is_constructible_v<Code, int>);
static_assert(!std::is_convertible_v<Code, int>);
static_assert(!std::is_default_constructible_v<Code>);
static_assert(!ExposesNative<Parcel> && !ExposesBackend<Parcel>);
static_assert(sizeof(Parcel) == sizeof(Native));
static_assert(sizeof(core::owned<Parcel>) == sizeof(Native));
static_assert(core::Reference<Parcel> && core::Reference<Native>);
static_assert(std::is_trivially_copyable_v<Parcel>);
static_assert(std::is_trivially_destructible_v<Parcel>);
static_assert(!std::is_copy_constructible_v<core::owned<Parcel>>);
static_assert(std::is_nothrow_move_constructible_v<core::owned<Parcel>>);
static_assert(std::is_nothrow_move_assignable_v<core::owned<Parcel>>);
static_assert(!std::is_convertible_v<core::owned<Parcel>, Parcel>);
static_assert(noexcept(Parcel::borrow(Native{})));
static_assert(std::same_as<decltype(Parcel::borrow(Native{})), Parcel>);
static_assert(std::is_same_v<decltype(std::declval<const Parcel&>().read_int()),
                             std::expected<std::int32_t, Error>>);

int checks = 0;
void check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "Parcel frontend: %s\n", message);
        std::terminate();
    }
}

void round_trip() noexcept {
    const auto before = testing::ndk_host::live_parcels();
    {
        auto owner = Parcel::obtain();
        check(owner.has_value(), "obtain must return one owner");
        Parcel borrowed = owner->get();
        Parcel copied = borrowed;
        const Parcel immutable = copied;
        check(testing::ndk_host::live_parcels() == before + 1, "borrows must not allocate owners");
        check(borrowed.write_int(42).has_value(), "write int");
        check(borrowed.write_long(-9000000000LL).has_value(), "write long");
        check(borrowed.write_boolean(true).has_value(), "write boolean");
        check(borrowed.write_float(1.5F).has_value(), "write float");
        check(borrowed.write_double(-7.25).has_value(), "write double");
        check(borrowed.write_string("h\xc3\xa9llo \xf0\x9f\x8c\x8d").has_value(), "write Unicode");
        check(borrowed.write_string(std::nullopt).has_value(), "write null string");
        check(borrowed.data_position() == borrowed.data_size(), "cursor follows writes");
        check(copied.set_data_position(0).has_value(), "rewind through a copied borrow");
        check(immutable.read_int() == 42, "read int through a const ownership borrow");
        check(immutable.read_long() == -9000000000LL, "read long");
        check(immutable.read_boolean() == true, "read boolean");
        check(immutable.read_float() == 1.5F, "read float");
        check(immutable.read_double() == -7.25, "read double");
        auto text = immutable.read_string();
        check(text && *text == "h\xc3\xa9llo \xf0\x9f\x8c\x8d", "Unicode remains UTF-8 at the frontend");
        auto missing = immutable.read_string();
        check(missing && !missing->has_value(), "null string remains distinct from empty");
        auto failure = immutable.read_int();
        check(!failure && failure.error().code == Code::out_of_bounds(), "read failure preserves the exported code");
        check(failure.error().position == immutable.data_size(), "failure retains cursor");
        check(!failure.error().message().empty(), "failure retains static diagnostic");
        auto moved = std::move(*owner);
        check(moved->data_position() == moved->data_size(), "owner move retains native cursor");
    }
    check(testing::ndk_host::live_parcels() == before, "exactly one owner is destroyed");
}

void borrow_backend_view() noexcept {
    constexpr auto word_bytes = static_cast<std::int32_t>(sizeof(std::int32_t));
    const auto before = testing::ndk_host::live_parcels();
    {
        auto owner = Native::create();
        check(owner.has_value(), "obtain the independently owned backend Parcel");
        const auto native = owner->get();
        {
            const auto parcel = Parcel::borrow(native);
            const auto copy = parcel;
            check(testing::ndk_host::live_parcels() == before + 1,
                  "frontend borrowing acquires no native ownership");
            check(native.write_i32(73).has_value() && copy.data_position() == word_bytes,
                  "frontend borrow observes the original backend cursor");
            check(parcel.write_long(-9000000000LL).has_value(), "frontend borrow writes the original storage");
            check(native.position() == word_bytes + static_cast<std::int32_t>(sizeof(std::int64_t)) &&
                  native.size() == parcel.data_size(), "backend observes frontend writes without a Parcel copy");
            check(native.set_position(0).has_value() && copy.read_int() == 73,
                  "native rewind immediately changes the frontend cursor");
            check(native.read_i64() == -9000000000LL && parcel.data_position() == parcel.data_size(),
                  "frontend and backend reads consume one shared cursor");
        }
        check(testing::ndk_host::live_parcels() == before + 1,
              "frontend view destruction preserves the backend owner");
        check(native.set_position(0).has_value() && native.read_i32() == 73,
              "the original backend remains usable after frontend views are destroyed");
    }
    check(testing::ndk_host::live_parcels() == before, "only the backend owner deletes the native Parcel");
    const auto empty = Parcel::borrow(Native{}).read_int();
    check(!empty && empty.error().code == Code::null_parcel(), "borrowing an empty backend preserves its typed failure");
}

void explicit_failures() noexcept {
    const Parcel empty;
    auto null = empty.read_int();
    check(!null && null.error().code == Code::null_parcel(), "empty view reports typed failure");
    const std::array<std::uint8_t, 1> unaligned{0};
    auto bad_import = Parcel::from_bytes(unaligned);
    check(!bad_import && bad_import.error().code == Code::invalid_argument(), "unaligned bytes are rejected");
    const std::array<std::uint8_t, 4> bytes{7, 0, 0, 0};
    auto imported = Parcel::from_bytes(bytes);
    check(imported && (*imported)->read_int() == 7, "aligned object-free bytes import");
    auto past_end = (*imported)->set_data_position(8);
    check(!past_end && past_end.error().code == Code::out_of_bounds(), "seek preserves the exported bounds error");
    check((*imported)->data_position() == 4, "failed seek preserves cursor");
    check((*imported)->set_data_position(0).has_value(), "rewind imported parcel");
    auto too_large = (*imported)->write_string("abc", 2);
    check(!too_large && too_large.error().code == Code::allocation_limit(), "string limit remains typed");
    check((*imported)->data_position() == 0, "rejected write preserves cursor");
}


template<class T, std::size_t Count>
bool matches(const std::expected<std::optional<std::vector<T>>, Error>& actual,
             const std::array<T, Count>& expected) noexcept {
    return actual && actual->has_value() && std::ranges::equal(**actual, expected);
}

void array_round_trip() noexcept {
    const auto before = testing::ndk_host::live_parcels();
    {
        auto owner = Parcel::obtain();
        check(owner.has_value(), "obtain array fixture");
        const Parcel parcel = owner->get();
        const Parcel copied = parcel;
        const std::array<std::int32_t, 3> integers{7, -3, 90000};
        const std::array<std::int64_t, 2> longs{-9000000000LL, 9000000000LL};
        const std::array<float, 3> floats{1.5F, -0.25F, 0.0F};
        const std::array<double, 2> doubles{-7.25, 1024.5};
        const std::array<std::int8_t, 4> bytes{-128, -1, 0, 127};
        const std::array<std::optional<std::string_view>, 3> strings{
            std::nullopt, std::string_view{}, std::string_view{"h\xc3\xa9llo"}};
        check(parcel.write_int_array(std::span<const std::int32_t>{integers}).has_value(), "write int array");
        check(parcel.write_long_array(std::span<const std::int64_t>{longs}).has_value(), "write long array");
        check(parcel.write_float_array(std::span<const float>{floats}).has_value(), "write float array");
        check(parcel.write_double_array(std::span<const double>{doubles}).has_value(), "write double array");
        check(parcel.write_byte_array(std::span<const std::int8_t>{bytes}).has_value(), "write signed byte array");
        check(parcel.write_string_array(std::span<const std::optional<std::string_view>>{strings}).has_value(),
              "write string array with null and empty elements");
        check(parcel.write_int(73).has_value(), "ordinary scalar follows array payloads");
        check(copied.set_data_position(0).has_value(), "rewind arrays through copied view");
        check(matches(copied.read_int_array(), integers), "read exact int array values");
        check(matches(copied.read_long_array(), longs), "read exact long array values");
        check(matches(copied.read_float_array(), floats), "read exact float array values");
        check(matches(copied.read_double_array(), doubles), "read exact double array values");
        check(matches(copied.read_byte_array(), bytes), "read exact signed byte array values");
        const auto texts = copied.read_string_array();
        const std::array<std::optional<std::string>, 3> expected_strings{
            std::nullopt, std::string{}, std::string{"h\xc3\xa9llo"}};
        check(matches(texts, expected_strings), "string elements preserve null, empty, and UTF-8");
        check(copied.read_int() == 73 && parcel.data_position() == parcel.data_size(),
              "array and scalar methods share the same cursor");
        check(testing::ndk_host::live_parcels() == before + 1,
              "array methods allocate no additional native Parcel owners");
    }
    check(testing::ndk_host::live_parcels() == before, "array owner cleanup occurs exactly once");
}

void array_null_and_empty() noexcept {
    auto owner = Parcel::obtain();
    check(owner.has_value(), "obtain nullable-array fixture");
    const Parcel parcel = owner->get();
    check(parcel.write_int_array(std::nullopt).has_value(), "write null int array");
    check(parcel.write_int_array(std::span<const std::int32_t>{}).has_value(), "write empty int array");
    check(parcel.write_string_array(std::nullopt).has_value(), "write null string array");
    check(parcel.write_string_array(std::span<const std::optional<std::string_view>>{}).has_value(),
          "write empty string array");
    check(parcel.set_data_position(0).has_value(), "rewind nullable-array fixture");
    const auto null_ints = parcel.read_int_array();
    check(null_ints && !null_ints->has_value(), "null int array remains absent");
    const auto empty_ints = parcel.read_int_array();
    check(empty_ints && empty_ints->has_value() && (*empty_ints)->empty(), "empty int array remains present");
    const auto null_strings = parcel.read_string_array();
    check(null_strings && !null_strings->has_value(), "null string array remains absent");
    const auto empty_strings = parcel.read_string_array();
    check(empty_strings && empty_strings->has_value() && (*empty_strings)->empty(),
          "empty string array remains present");
}

void array_limits() noexcept {
    auto owner = Parcel::obtain();
    check(owner.has_value(), "obtain array-limit fixture");
    const Parcel parcel = owner->get();
    const std::array<std::int32_t, 3> integers{1, 2, 3};
    const auto rejected_write = parcel.write_int_array(std::span<const std::int32_t>{integers}, 2);
    check(!rejected_write && rejected_write.error().code == Code::allocation_limit() && parcel.data_position() == 0,
          "explicit array write count reaches backend without moving cursor on rejection");
    check(parcel.write_int_array(std::span<const std::int32_t>{integers}, 3).has_value(), "exact element limit writes");
    check(parcel.set_data_position(0).has_value(), "rewind array count fixture");
    const auto rejected_read = parcel.read_int_array(2);
    check(!rejected_read && rejected_read.error().code == Code::allocation_limit() && parcel.data_position() == 0,
          "explicit array read count reaches backend without moving cursor on rejection");
    check(matches(parcel.read_int_array(3), integers), "exact element limit reads");

    const std::array<std::optional<std::string_view>, 2> strings{std::string_view{"aa"}, std::string_view{"bbb"}};
    const auto start = parcel.data_position();
    const auto rejected_count = parcel.write_string_array(std::span<const std::optional<std::string_view>>{strings}, 1);
    check(!rejected_count && rejected_count.error().code == Code::allocation_limit(), "string array forwards count limit");
    const auto rejected_element = parcel.write_string_array(std::span<const std::optional<std::string_view>>{strings}, 2, 2);
    check(!rejected_element && rejected_element.error().code == Code::allocation_limit(), "string array forwards per-string limit");
    const auto rejected_total = parcel.write_string_array(std::span<const std::optional<std::string_view>>{strings}, 2, 3, 4);
    check(!rejected_total && rejected_total.error().code == Code::allocation_limit() && parcel.data_position() == start,
          "string array forwards aggregate limit before writing");
    check(parcel.write_string_array(std::span<const std::optional<std::string_view>>{strings}, 2, 3, 5).has_value(),
          "string array accepts exact three limits");
    check(parcel.set_data_position(start).has_value(), "rewind string-array limit fixture");
    const auto count_failure = parcel.read_string_array(1, 3, 5);
    check(!count_failure && count_failure.error().code == Code::allocation_limit() && parcel.data_position() == start,
          "string-array count rejection preserves the original cursor");
    const auto string_failure = parcel.read_string_array(2, 2, 5);
    check(!string_failure && string_failure.error().code == Code::allocation_limit() &&
          string_failure.error().position == parcel.data_position(), "string-array element failure preserves backend cursor");
    check(parcel.set_data_position(start).has_value(), "rewind for aggregate read limit");
    const auto total_failure = parcel.read_string_array(2, 3, 4);
    check(!total_failure && total_failure.error().code == Code::allocation_limit() &&
          total_failure.error().position == parcel.data_position(), "string-array aggregate read limit is forwarded");
    check(parcel.set_data_position(start).has_value(), "rewind for exact string-array limits");
    const auto success = parcel.read_string_array(2, 3, 5);
    const std::array<std::optional<std::string>, 2> expected{std::string{"aa"}, std::string{"bbb"}};
    check(matches(success, expected), "string array reads with exact three limits");
}

} // namespace

int main() noexcept {
    round_trip();
    borrow_backend_view();
    explicit_failures();
    array_round_trip();
    array_null_and_empty();
    array_limits();
    std::printf("Parcel frontend: %d checks passed (genuine AOSP host Parcel)\n", checks);
}
