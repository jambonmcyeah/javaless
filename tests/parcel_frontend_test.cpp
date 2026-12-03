#include <javaless/os/parcel.hpp>

#include "ndk_host/parcel_test_support.hpp"

#include <array>
#include <cstdio>
#include <exception>
#include <memory>
#include <type_traits>

namespace {

using Parcel = jl::os::Parcel<>;
using Code = jl::os::ParcelErrorCode<>;
using Error = jl::os::ParcelError<>;
using Native = jl::backend::ndk::Parcel;
using Provider = jl::DefaultBackend;

// A complete type-only reader shape makes the negative cases isolate the
// changed domain/signature rather than fail for a missing unrelated method.
struct ReaderShape {
    using Domain = jl::backend::ndk::ParcelDomain;
    template<class V> using Result = std::expected<V, jl::semantic::ParcelError<Domain>>;
    explicit ReaderShape(Native) noexcept;
    std::int32_t position() const noexcept;
    std::int32_t size() const noexcept;
    Result<void> set_position(std::int32_t) noexcept;
    Result<void> skip_bytes(std::int64_t) noexcept;
    Result<std::int32_t> read_i32() noexcept;
    Result<std::int64_t> read_i64() noexcept;
    Result<bool> read_bool() noexcept;
    Result<float> read_float() noexcept;
    Result<double> read_double() noexcept;
    Result<std::optional<std::string>> read_string(std::size_t) noexcept;
};
struct WrongDomain : ReaderShape {
    using ReaderShape::ReaderShape;
    using Domain = jl::semantic::FrontendDomain<Provider>;
};
struct ThrowingReader : ReaderShape {
    using ReaderShape::ReaderShape;
    using Signature = Result<std::int32_t>();
    [[maybe_unused]] inline static Signature* read_i32 = nullptr;
};
struct NoParcel : Provider { using Parcel = void; };
struct InvalidParcel : Provider { using Parcel = int; };
struct OtherProvider : Provider {};

template<class T>
concept ExposesNative = requires(T& value) { value.native_handle(); };
template<class T>
concept ExposesBackend = requires(T& value) { value.backend(); };

static_assert(jl::backend::Backend<Provider>);
static_assert(jl::backend::ParcelProvider<Provider>);
static_assert(jl::backend::ParcelReader<ReaderShape, Native>);
static_assert(!jl::backend::ParcelReader<WrongDomain, Native>);
static_assert(!jl::backend::ParcelReader<ThrowingReader, Native>);
static_assert(jl::backend::Backend<NoParcel>);
static_assert(!jl::backend::ParcelProvider<NoParcel>);
static_assert(!jl::backend::Backend<InvalidParcel>);
static_assert(!jl::backend::ParcelProvider<int>);
static_assert(!std::is_same_v<Error, jl::backend::ndk::ParcelError>);
static_assert(!std::is_same_v<Error, jl::os::ParcelError<OtherProvider>>);
static_assert(!std::is_same_v<Code, jl::backend::ndk::ParcelErrorCode>);
static_assert(!std::is_constructible_v<Code, int>);
static_assert(!std::is_convertible_v<Code, int>);
static_assert(!std::is_default_constructible_v<Code>);
static_assert(!ExposesNative<Parcel> && !ExposesBackend<Parcel>);
static_assert(sizeof(Parcel) == sizeof(Native));
static_assert(sizeof(jl::owned<Parcel>) == sizeof(Native));
static_assert(jl::Reference<Parcel> && jl::Reference<Native>);
static_assert(std::is_trivially_copyable_v<Parcel>);
static_assert(std::is_trivially_destructible_v<Parcel>);
static_assert(!std::is_copy_constructible_v<jl::owned<Parcel>>);
static_assert(std::is_nothrow_move_constructible_v<jl::owned<Parcel>>);
static_assert(std::is_nothrow_move_assignable_v<jl::owned<Parcel>>);
static_assert(!std::is_convertible_v<jl::owned<Parcel>, Parcel>);
static_assert(std::is_same_v<decltype(std::declval<const Parcel&>().read_int()),
                             std::expected<std::int32_t, Error>>);
static_assert(jl::semantic::parcel_codes_correspond<jl::backend::ndk::ParcelDomain,
    jl::semantic::FrontendDomain<Provider>>());

int checks = 0;
void check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "Parcel frontend: %s\n", message);
        std::terminate();
    }
}

void round_trip() noexcept {
    const auto before = jl::testing::ndk_host::live_parcels();
    {
        auto owner = Parcel::obtain();
        check(owner.has_value(), "obtain must return one owner");
        Parcel borrowed = owner->get();
        Parcel copied = borrowed;
        const Parcel immutable = copied;
        check(jl::testing::ndk_host::live_parcels() == before + 1, "borrows must not allocate owners");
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
        check(!failure && failure.error().code == Code::out_of_bounds(), "read failure maps to frontend code");
        check(failure.error().position == immutable.data_size(), "failure retains cursor");
        check(!failure.error().message().empty(), "failure retains static diagnostic");
        auto moved = std::move(*owner);
        check(moved->data_position() == moved->data_size(), "owner move retains native cursor");
    }
    check(jl::testing::ndk_host::live_parcels() == before, "exactly one owner is destroyed");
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
    check(!past_end && past_end.error().code == Code::out_of_bounds(), "seek uses frontend bounds error");
    check((*imported)->data_position() == 4, "failed seek preserves cursor");
    check((*imported)->set_data_position(0).has_value(), "rewind imported parcel");
    auto too_large = (*imported)->write_string("abc", 2);
    check(!too_large && too_large.error().code == Code::allocation_limit(), "string limit remains typed");
    check((*imported)->data_position() == 0, "rejected write preserves cursor");
}

} // namespace

int main() noexcept {
    round_trip();
    explicit_failures();
    std::printf("Parcel frontend: %d checks passed (genuine AOSP host Parcel)\n", checks);
}
