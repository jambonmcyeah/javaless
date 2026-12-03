#include "parcel/bundle_codec.h"

#include <javaless/backend/parcel_codec.hpp>
#include <javaless/os/bundle.hpp>
#include <javaless/os/parcel.hpp>

#include "ndk_host/parcel_test_support.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

using Bundle = jl::core::BundleData;
using Codec = jl::backend::android17::ParcelCodec<std::optional<Bundle>>;
using FormatError = jl::backend::android17::BundleError;
using FormatCode = jl::backend::android17::BundleErrorCode;
using Parcel = jl::backend::ndk::Parcel;
using Reader = jl::backend::ndk::ParcelReader;
using Writer = jl::backend::ndk::ParcelWriter;
using TransportError = jl::backend::ndk::ParcelError;

int checks = 0;
int failures = 0;

void check(bool condition, const char* detail) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", detail);
    }
}

void require(bool condition) noexcept {
    if (!condition) {
        std::fputs("Bundle fixture operation failed\n", stderr);
        std::terminate();
    }
}

template<class T, class E>
[[nodiscard]] T take(std::expected<T, E> value) noexcept {
    require(value.has_value());
    return std::move(*value);
}

void put(std::expected<void, TransportError> result) noexcept { require(result.has_value()); }

struct Fixture {
    jl::owned<Parcel> owner = take(Parcel::create());
    [[nodiscard]] Writer writer() noexcept { return Writer(owner.get()); }
    [[nodiscard]] Reader reader(std::int32_t position = 0) noexcept {
        auto view = writer();
        put(view.set_position(position));
        return Reader(owner.get());
    }
};

struct Frame { std::int32_t start; std::int32_t payload; };

[[nodiscard]] Frame begin(Writer& writer, std::int32_t entries) noexcept {
    const auto start = writer.position();
    put(writer.write_i32(0));
    put(writer.write_i32(0x4c444e42));
    const auto payload = writer.position();
    put(writer.write_i32(entries));
    return {start, payload};
}

void end(Writer& writer, Frame frame, bool has_intent = false) noexcept {
    const auto position = writer.position();
    put(writer.set_position(frame.start));
    put(writer.write_i32(position - frame.payload));
    put(writer.set_position(position));
    put(writer.write_bool(has_intent));
}

void key(Writer& writer, std::optional<std::string_view> name, std::int32_t tag) noexcept {
    put(writer.write_string(name));
    put(writer.write_i32(tag));
}

void int_array(Writer& writer, std::span<const std::int32_t> values) noexcept {
    put(writer.write_i32(static_cast<std::int32_t>(values.size())));
    for (const auto value : values) put(writer.write_i32(value));
}

void check_format(const std::expected<Codec::Value, Codec::Error>& result,
                  FormatCode code, const char* detail) noexcept {
    const auto* failure = !result ? std::get_if<FormatError>(&result.error()) : nullptr;
    check(failure != nullptr && failure->code == code, detail);
}

void nullable_empty_and_frontend() noexcept {
    for (const auto length : {-1, 0}) {
        Fixture fixture;
        auto writer = fixture.writer();
        put(writer.write_i32(length));
        put(writer.write_i32(123456));
        auto reader = fixture.reader();
        const auto value = Codec::read(reader);
        check(value.has_value(), "nullable/empty Bundle accepted");
        if (value) {
            check(value->has_value() == (length == 0), "null and empty Bundle are distinct");
            if (*value) check((*value)->entries.empty() && !(*value)->has_intent, "empty Bundle has no phantom trailer");
        }
        check(reader.position() == 4 && take(reader.read_i32()) == 123456,
              "nullable/empty Bundle consumes only length word");
    }
    using Provider = jl::testing::BundleProvider;
    using PublicBundle = jl::os::Bundle<Provider>;
    static_assert(std::same_as<PublicBundle, Bundle>);
    static_assert(jl::backend::ParcelReadable<Provider, std::optional<PublicBundle>>);
    static_assert(!jl::backend::ParcelWritable<Provider, std::optional<PublicBundle>>);
    static_assert(!jl::backend::ParcelReadable<Provider, Bundle>);
    static_assert(jl::backend::ClosedCode<FormatCode>);
    auto owner = take(jl::os::Parcel<Provider>::obtain());
    put(owner->write_int(4));
    put(owner->write_int(0x4c444e42));
    put(owner->write_int(0));
    put(owner->write_boolean(true));
    put(owner->write_int(999));
    put(owner->set_data_position(0));
    const auto result = owner->read<std::optional<PublicBundle>>();
    check(result && *result && (*result)->entries.empty() && (*result)->has_intent,
          "single public Parcel reads provider-associated Bundle through codec contract");
    check(owner->data_position() == 16 && take(owner->read_int()) == 999,
          "framed empty Bundle consumes its external has_intent trailer exactly");
}

void scalars_arrays_and_owned_values() noexcept {
    Fixture fixture;
    auto writer = fixture.writer();
    const auto outer = begin(writer, 11);
    key(writer, "null", -1);
    key(writer, "text", 0); put(writer.write_string("snowman ☃ and emoji 🙂"));
    key(writer, "integer", 1); put(writer.write_i32(-42));
    key(writer, "long", 6); put(writer.write_i64(-1234567890123LL));
    key(writer, "float", 7); put(writer.write_float(1.25F));
    key(writer, "double", 8); put(writer.write_double(-2.5));
    key(writer, "boolean", 9); put(writer.write_bool(true));
    key(writer, "nested", 3);
    const auto inner = begin(writer, 1);
    key(writer, std::nullopt, 1); put(writer.write_i32(7));
    end(writer, inner, true);
    key(writer, "ints", 18); int_array(writer, std::array<std::int32_t, 3>{-1, 0, 0x7fffffff});
    key(writer, "strings", 14);
    put(writer.write_i32(3)); put(writer.write_string("é")); put(writer.write_string(std::nullopt));
    put(writer.write_string(""));
    key(writer, "null_string", 0); put(writer.write_string(std::nullopt));
    end(writer, outer);
    auto reader = fixture.reader();
    auto result = Codec::read(reader);
    check(result && *result && (*result)->entries.size() == 11, "decode actual scalar/array/nested values");
    if (!result || !*result) return;
    auto snapshot = **result;
    fixture.owner.reset();
    const auto& entries = snapshot.entries;
    check(std::holds_alternative<std::monostate>(entries[0].value), "VAL_NULL is an actual null value");
    check(std::get<std::string>(entries[1].value) == "snowman ☃ and emoji 🙂", "NDK String16 conversion preserves UTF-8 content");
    check(std::get<std::int32_t>(entries[2].value) == -42, "integer value preserved");
    check(std::get<std::int64_t>(entries[3].value) == -1234567890123LL, "long value preserved");
    check(std::get<float>(entries[4].value) == 1.25F && std::get<double>(entries[5].value) == -2.5,
          "floating values preserved without register/presence substitutes");
    check(std::get<bool>(entries[6].value), "boolean value preserved");
    const auto& nested = std::get<Bundle>(entries[7].value);
    check(nested.has_intent && nested.entries.size() == 1 && !nested.entries[0].key &&
          std::get<std::int32_t>(nested.entries[0].value) == 7, "nested Bundle owns nullable key and trailer metadata");
    check(std::get<std::vector<std::int32_t>>(entries[8].value) == std::vector<std::int32_t>({-1, 0, 0x7fffffff}),
          "int array decoded through shared bounded NDK operations");
    const auto& strings = std::get<jl::core::BundleStringArray>(entries[9].value);
    check(strings.size() == 3 && strings[0] == "é" && !strings[1] && strings[2] == "",
          "string array distinguishes null and empty elements");
    check(std::holds_alternative<std::monostate>(entries[10].value), "null typed string is Java null, not an empty string");
    check(entries[0].key == "null" && entries[10].key == "null_string" && !snapshot.has_intent,
          "entry ordering and parent trailer survive after the Parcel is released");
}

void null_and_empty_arrays() noexcept {
    for (const auto tag : {14, 18}) {
        for (const auto count : {-1, 0}) {
            Fixture fixture;
            auto writer = fixture.writer();
            const auto frame = begin(writer, 1);
            key(writer, "array", tag); put(writer.write_i32(count)); end(writer, frame);
            auto reader = fixture.reader();
            const auto result = Codec::read(reader);
            check(result && *result, "nullable/empty array value accepted");
            if (!result || !*result) continue;
            const auto& value = (*result)->entries[0].value;
            if (count == -1) check(std::holds_alternative<std::monostate>(value), "null array is Java null");
            else if (tag == 14) check(std::get<jl::core::BundleStringArray>(value).empty(), "empty string array remains array");
            else check(std::get<std::vector<std::int32_t>>(value).empty(), "empty int array remains array");
        }
    }
}

void unsupported_tags_and_encoding() noexcept {
    for (const auto tag : {2, 4, 5, 10, 11, 12, 13, 15, 16, 17, 19, 20, 21, 22, 23, 24, 25,
                           26, 27, 28, 29, 30, 31, 32, 0x7777}) {
        Fixture fixture;
        auto writer = fixture.writer();
        put(writer.write_i32(42));
        const auto frame = begin(writer, 1);
        key(writer, "unsupported", tag); end(writer, frame);
        auto reader = fixture.reader(4);
        const auto result = Codec::read(reader);
        check_format(result, FormatCode::unsupported_type(), "unsupported value is an error, never a successful skip");
        if (!result) {
            const auto* error = std::get_if<FormatError>(&result.error());
            check(error && error->value_tag == tag && error->position > 4, "unsupported-type error retains exact tag and offset");
        }
        check(reader.position() == 4, "unsupported child restores the top-level entry cursor");
    }
    Fixture fixture;
    auto writer = fixture.writer();
    put(writer.write_i32(4)); put(writer.write_i32(0x4c444e44)); put(writer.write_i32(0));
    put(writer.write_bool(false));
    auto reader = fixture.reader();
    check_format(Codec::read(reader), FormatCode::unsupported_encoding(), "native BNDN is explicitly unsupported");
    check(reader.position() == 0, "native encoding rejection restores cursor");
}

void malformed_frames() noexcept {
    for (const auto length : {-2, 2, 6}) {
        Fixture fixture;
        auto writer = fixture.writer(); put(writer.write_i32(length));
        auto reader = fixture.reader();
        check_format(Codec::read(reader), FormatCode::invalid_frame(), "invalid length rejected");
        check(reader.position() == 0, "invalid frame restores cursor");
    }
    for (const auto length : {1024 * 1024 + 4, 0x7ffffffc}) {
        Fixture fixture;
        auto writer = fixture.writer(); put(writer.write_i32(length));
        auto reader = fixture.reader();
        check_format(Codec::read(reader), FormatCode::limit_exceeded(), "frame byte limit checked before allocation or addition");
    }
    for (const auto count : {-1, 1, 0x7fffffff}) {
        Fixture fixture;
        auto writer = fixture.writer();
        const auto frame = begin(writer, count); end(writer, frame);
        auto reader = fixture.reader();
        check_format(Codec::read(reader), FormatCode::invalid_frame(), "entry count must fit its own frame");
    }
    Fixture extra;
    auto writer = extra.writer();
    const auto frame = begin(writer, 0); put(writer.write_i32(123)); end(writer, frame);
    auto reader = extra.reader();
    check_format(Codec::read(reader), FormatCode::invalid_frame(), "unconsumed payload bytes are not skipped as successful values");
    Fixture bad_magic;
    writer = bad_magic.writer();
    put(writer.write_i32(4)); put(writer.write_i32(0)); put(writer.write_i32(0)); put(writer.write_bool(false));
    reader = bad_magic.reader();
    check_format(Codec::read(reader), FormatCode::invalid_frame(), "invalid Bundle magic rejected");
    Fixture boolean;
    writer = boolean.writer();
    const auto boolean_frame = begin(writer, 0); end(writer, boolean_frame);
    put(writer.set_position(12)); put(writer.write_i32(2));
    reader = boolean.reader();
    const auto result = Codec::read(reader);
    check(result && *result && (*result)->has_intent,
          "nonzero trailer follows Java and NDK boolean semantics");
    check(reader.position() == 16, "accepted nonzero trailer consumes exactly one word");
}

void duplicates_and_truncation() noexcept {
    for (const auto name : {std::optional<std::string_view>{"same"}, std::optional<std::string_view>{}}) {
        Fixture fixture;
        auto writer = fixture.writer();
        const auto frame = begin(writer, 2);
        key(writer, name, 1); put(writer.write_i32(1));
        key(writer, name, 1); put(writer.write_i32(2)); end(writer, frame);
        auto reader = fixture.reader();
        check_format(Codec::read(reader), FormatCode::duplicate_key(), "duplicate normal/null keys rejected");
        check(reader.position() == 0, "duplicate-key failure restores cursor");
    }
    Fixture fixture;
    auto writer = fixture.writer();
    const auto frame = begin(writer, 1);
    key(writer, "text", 0); put(writer.write_string("Unicode 🙂")); end(writer, frame, true);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(writer.size()));
    require(AParcel_marshal(fixture.owner.get().native_handle(), bytes.data(), 0, bytes.size()) == STATUS_OK);
    for (std::size_t count = 0; count < bytes.size(); count += 4) {
        auto owner = take(Parcel::from_bytes(std::span(bytes).first(count)));
        Reader reader(owner.get());
        const auto result = Codec::read(reader);
        check(!result, "every aligned truncated frame prefix rejected");
        check(reader.position() == 0, "truncated frame restores original cursor");
    }
    Fixture crossing;
    writer = crossing.writer();
    const auto crossing_frame = begin(writer, 1);
    key(writer, "string", 0);
    put(writer.write_i32(8)); // claims UTF-16 bytes beyond this frame
    end(writer, crossing_frame);
    for (int index = 0; index < 8; ++index) put(writer.write_i32(0));
    auto reader = crossing.reader();
    const auto result = Codec::read(reader);
    check(!result && std::holds_alternative<TransportError>(result.error()),
          "bounded NDK reader cannot borrow string bytes from trailer/following argument");
    check(reader.position() == 0, "cross-frame value read restores cursor");
}

void nested(Writer& writer, int depth) noexcept {
    const auto frame = begin(writer, depth > 1 ? 1 : 0);
    if (depth > 1) {
        key(writer, "child", 3);
        nested(writer, depth - 1);
    }
    end(writer, frame);
}

void aggregate_limits() noexcept {
    for (const auto depth : {16, 17}) {
        Fixture fixture;
        auto writer = fixture.writer(); nested(writer, depth);
        auto reader = fixture.reader();
        const auto result = Codec::read(reader);
        if (depth == 16) check(result.has_value(), "sixteen actual Bundle levels accepted");
        else {
            check_format(result, FormatCode::limit_exceeded(), "seventeenth Bundle level rejected");
            check(reader.position() == 0, "nesting-limit failure restores top-level cursor");
        }
    }
    for (const auto elements : {2047, 2048}) {
        Fixture fixture;
        auto writer = fixture.writer();
        const auto frame = begin(writer, 2);
        std::vector<std::int32_t> values(static_cast<std::size_t>(elements), 9);
        key(writer, "first", 18); int_array(writer, values);
        key(writer, "second", 18); int_array(writer, values); end(writer, frame);
        auto reader = fixture.reader();
        const auto result = Codec::read(reader);
        if (elements == 2047) check(result.has_value(), "4096 total entries plus array elements accepted");
        else check(!result, "item limit is shared across arrays, not reset per value");
    }
    Fixture utf8;
    auto writer = utf8.writer();
    const auto frame = begin(writer, 2);
    std::string text;
    text.reserve(540000);
    for (int i = 0; i < 180000; ++i) text += "\xe0\xa0\x80";
    key(writer, "a", 0); put(writer.write_string(text));
    key(writer, "b", 0); put(writer.write_string(text)); end(writer, frame);
    check(writer.size() < 1024 * 1024, "UTF-8 expansion fixture fits encoded frame-byte limit");
    auto reader = utf8.reader();
    const auto result = Codec::read(reader);
    check(!result, "decoded UTF-8 total is bounded across multiple strings");
    check(reader.position() == 0, "aggregate string-limit failure restores cursor");
}

} // namespace

int main() noexcept {
    const auto baseline = jl::testing::ndk_host::live_parcels();
    nullable_empty_and_frontend();
    scalars_arrays_and_owned_values();
    null_and_empty_arrays();
    unsupported_tags_and_encoding();
    malformed_frames();
    duplicates_and_truncation();
    aggregate_limits();
    check(jl::testing::ndk_host::live_parcels() == baseline, "codec success/failure fixtures release every owned Parcel");
    std::printf("android17_bundle_codec_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
