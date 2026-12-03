#include <sdk/os/parcel.hpp>
#include <sdk/os/bundle.hpp>

#include "ndk_host/parcel_test_support.hpp"

#include <array>
#include <cstdio>
#include <exception>
#include <memory>
#include <type_traits>
#include <variant>

namespace {

using Native = backend::ndk::os::Parcel;
using TransportError = Native::Error;
using PrimitiveProvider = backend::DefaultBackend;

struct Pair {
    std::int32_t first;
    std::int32_t second;
    friend constexpr bool operator==(Pair, Pair) noexcept = default;
};
class [[clang::trivial_abi]] FormatCode final {
public:
    [[nodiscard]] static constexpr FormatCode invalid_pair() noexcept { return FormatCode{Kind::invalid_pair}; }
    friend constexpr bool operator==(FormatCode, FormatCode) noexcept = default;
private:
    enum class Kind { invalid_pair };
    explicit constexpr FormatCode(Kind kind) noexcept : kind_(kind) {}
    Kind kind_;
};
struct FormatError {
    FormatCode code;
    std::int32_t rejected;
};
using PairError = std::variant<TransportError, FormatError>;

template<backend::contracts::os::ParcelValue Value> struct Codec;
struct Provider : PrimitiveProvider {
    template<backend::contracts::os::ParcelValue Value> using ParcelCodec = Codec<Value>;
};
using Parcel = sdk::os::Parcel<Provider>;
struct ExportProvider : Provider { using Bundle = Pair; };
static_assert(std::same_as<sdk::os::Bundle<ExportProvider>, Pair>);

// An intentionally small test-only format, not an Android Parcelable. It
// exercises the public provider hook over genuine AOSP-backed scalar I/O.
template<> struct Codec<Pair> {
    using Error = PairError;
    [[nodiscard]] static std::expected<Pair, Error> read(Native& reader) noexcept {
        const auto first = reader.read_i32();
        if (!first) return std::unexpected(Error{first.error()});
        const auto second = reader.read_i32();
        if (!second) return std::unexpected(Error{second.error()});
        if (*first < 0) return std::unexpected(Error{FormatError{FormatCode::invalid_pair(), *first}});
        return Pair{*first, *second};
    }
    [[nodiscard]] static std::expected<void, Error> write(Native& writer, const Pair& value) noexcept {
        if (value.first < 0) return std::unexpected(Error{FormatError{FormatCode::invalid_pair(), value.first}});
        if (auto result = writer.write_i32(value.first); !result) return std::unexpected(Error{result.error()});
        if (auto result = writer.write_i32(value.second); !result) return std::unexpected(Error{result.error()});
        return {};
    }
};

struct ReadOnly { std::int32_t number; };
template<> struct Codec<ReadOnly> {
    using Value = ReadOnly;
    using Error = TransportError;
    [[nodiscard]] static std::expected<Value, Error> read(Native& reader) noexcept {
        auto value = reader.read_i32();
        if (!value) return std::unexpected(std::move(value.error()));
        return Value{*value};
    }
};
struct WriteOnly { std::int32_t number; };
template<> struct Codec<WriteOnly> {
    using Value = WriteOnly;
    using Error = TransportError;
    [[nodiscard]] static std::expected<void, Error> write(Native& writer, const Value& value) noexcept {
        return writer.write_i32(value.number);
    }
};

struct FailingValue {};
class MoveOnlyFailure final {
public:
    FormatCode code = FormatCode::invalid_pair();
    std::unique_ptr<std::int32_t> payload;
    explicit MoveOnlyFailure(std::int32_t value) noexcept : payload(std::make_unique<std::int32_t>(value)) {}
    MoveOnlyFailure(MoveOnlyFailure&&) noexcept = default;
    MoveOnlyFailure& operator=(MoveOnlyFailure&&) noexcept = default;
    MoveOnlyFailure(const MoveOnlyFailure&) noexcept = delete;
    MoveOnlyFailure& operator=(const MoveOnlyFailure&) noexcept = delete;
};
template<> struct Codec<FailingValue> {
    using Value = FailingValue;
    using Error = MoveOnlyFailure;
    [[nodiscard]] static std::expected<Value, Error> read(Native&) noexcept {
        return std::unexpected(Error{91});
    }
    [[nodiscard]] static std::expected<void, Error> write(Native&, const Value&) noexcept {
        return std::unexpected(Error{37});
    }
};

struct Unknown {};
struct WrongValue {};
template<> struct Codec<WrongValue> : Codec<Pair> {};
struct WrongResult {};
template<> struct Codec<WrongResult> {
    using Value = WrongResult;
    using Error = PairError;
    static std::expected<std::int32_t, Error> read(Native&) noexcept;
    static std::expected<Value, Error> write(Native&, const Value&) noexcept;
};
struct WrongError {};
template<> struct Codec<WrongError> {
    using Value = WrongError;
    using Error = PairError;
    static std::expected<Value, TransportError> read(Native&) noexcept;
    static std::expected<void, TransportError> write(Native&, const Value&) noexcept;
};
struct Throwing {};
template<> struct Codec<Throwing> {
    using Value = Throwing;
    using Error = PairError;
    using ReadSignature = std::expected<Value, Error>(Native&);
    using WriteSignature = std::expected<void, Error>(Native&, const Value&);
    [[maybe_unused]] inline static ReadSignature* read = nullptr;
    [[maybe_unused]] inline static WriteSignature* write = nullptr;
};
struct WrongTransport {};
template<> struct Codec<WrongTransport> {
    using Value = WrongTransport;
    using Error = PairError;
    struct OtherParcel {};
    static std::expected<Value, Error> read(OtherParcel&) noexcept;
    static std::expected<void, Error> write(OtherParcel&, const Value&) noexcept;
};
struct MutableInput {};
template<> struct Codec<MutableInput> {
    using Value = MutableInput;
    using Error = PairError;
    static std::expected<void, Error> write(Native&, Value&) noexcept;
};
struct NumericError {};
template<> struct Codec<NumericError> {
    using Value = NumericError;
    using Error = int;
    static std::expected<Value, Error> read(Native&) noexcept;
    static std::expected<void, Error> write(Native&, const Value&) noexcept;
};
struct InstanceOnly {};
template<> struct Codec<InstanceOnly> {
    using Value = InstanceOnly;
    using Error = PairError;
    std::expected<Value, Error> read(Native&) noexcept;
    std::expected<void, Error> write(Native&, const Value&) noexcept;
};

template<class View, class Value>
concept CanRead = requires(const View& parcel) { parcel.template read<Value>(); };
template<class View, class Value>
concept CanWrite = requires(const View& parcel, const Value& value) { parcel.write(value); };

static_assert(backend::contracts::os::ParcelProvider<PrimitiveProvider>);
static_assert(!backend::contracts::os::ParcelReadable<Pair, PrimitiveProvider>);
static_assert(!backend::contracts::os::ParcelWritable<Pair, PrimitiveProvider>);
static_assert(!CanRead<sdk::os::Parcel<PrimitiveProvider>, Pair>);
static_assert(!CanWrite<sdk::os::Parcel<PrimitiveProvider>, Pair>);
static_assert(backend::contracts::os::ParcelProvider<Provider>);
static_assert(backend::contracts::os::ParcelReadable<Pair, Provider> && backend::contracts::os::ParcelWritable<Pair, Provider>);
static_assert(CanRead<Parcel, Pair> && CanWrite<Parcel, Pair>);
static_assert(CanRead<Parcel, ReadOnly> && !CanWrite<Parcel, ReadOnly>);
static_assert(!CanRead<Parcel, WriteOnly> && CanWrite<Parcel, WriteOnly>);
static_assert(!CanRead<Parcel, Unknown> && !CanWrite<Parcel, Unknown>);
static_assert(!CanRead<Parcel, WrongValue> && !CanWrite<Parcel, WrongValue>);
static_assert(!CanRead<Parcel, WrongResult> && !CanWrite<Parcel, WrongResult>);
static_assert(!CanRead<Parcel, WrongError> && !CanWrite<Parcel, WrongError>);
static_assert(!CanRead<Parcel, Throwing> && !CanWrite<Parcel, Throwing>);
static_assert(!CanRead<Parcel, WrongTransport> && !CanWrite<Parcel, WrongTransport>);
static_assert(!CanWrite<Parcel, MutableInput>);
static_assert(!CanRead<Parcel, NumericError> && !CanWrite<Parcel, NumericError>);
static_assert(!CanRead<Parcel, InstanceOnly> && !CanWrite<Parcel, InstanceOnly>);
static_assert(!CanRead<Parcel, void> && !CanRead<Parcel, Pair&> && !CanRead<Parcel, const Pair>);
static_assert(std::same_as<decltype(std::declval<const Parcel&>().read<Pair>()), std::expected<Pair, PairError>>);
static_assert(std::same_as<decltype(std::declval<const Parcel&>().write(Pair{0, 0})), std::expected<void, PairError>>);
static_assert(noexcept(std::declval<const Parcel&>().read<Pair>()));
static_assert(noexcept(std::declval<const Parcel&>().write(Pair{0, 0})));
static_assert(core::Reference<Parcel> && sizeof(Parcel) == sizeof(Native));

int checks = 0;
void check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "Parcel codecs: %s\n", message);
        std::terminate();
    }
}

void round_trip() noexcept {
    const auto live_before = testing::ndk_host::live_parcels();
    {
        auto owner = Parcel::obtain();
        check(owner.has_value(), "obtain one public Parcel owner");
        const Parcel parcel = owner->get();
        const Parcel copy = parcel;
        check(testing::ndk_host::live_parcels() == live_before + 1, "typed codec views add no native owner");
        check(parcel.write_int(19).has_value(), "ordinary operations share the same public entry point");
        check(parcel.write(Pair{7, -11}).has_value(), "selected typed writer succeeds");
        check(parcel.write(WriteOnly{23}).has_value(), "write-only codec needs no fake reader");
        check(parcel.data_size() == 16 && copy.data_position() == 16, "ordinary and typed writes share one cursor");
        check(copy.set_data_position(0).has_value() && parcel.read_int() == 19, "ordinary read after codec writes");
        check(copy.read<Pair>() == Pair{7, -11}, "typed reader returns the actual selected value");
        const auto read_only = parcel.read<ReadOnly>();
        check(read_only && read_only->number == 23, "read-only codec needs no fake writer");
        check(copy.data_position() == copy.data_size(), "typed codec advances the shared cursor");
        check(copy.write(Pair{3, 5}).has_value(), "a later write may grow the same parcel");
        check(copy.set_data_position(16).has_value() && parcel.read<Pair>() == Pair{3, 5},
              "typed reads observe the current parcel size after growth");
    }
    check(testing::ndk_host::live_parcels() == live_before, "typed calls preserve exactly-one-owner cleanup");
}

void borrowed_codec_dispatch() noexcept {
    constexpr auto word_bytes = static_cast<std::int32_t>(sizeof(std::int32_t));
    const auto before = testing::ndk_host::live_parcels();
    {
        auto owner = Native::create();
        check(owner.has_value(), "obtain the external owner for borrowed typed dispatch");
        const auto native = owner->get();
        {
            const auto parcel = Parcel::borrow(native);
            check(native.write_i32(17).has_value(), "write the native prefix before a typed value");
            check(parcel.write(Pair{29, -53}).has_value(), "borrowed frontend dispatches the selected typed writer");
            check(native.position() == word_bytes * 3, "typed writer advances the external backend cursor");
            check(native.write_i32(71).has_value() && native.set_position(0).has_value(),
                  "append a native tail and rewind the original Parcel");
            check(parcel.read_int() == 17 && parcel.read<Pair>() == Pair{29, -53},
                  "borrowed frontend dispatches the typed reader at the actual native cursor");
            check(native.read_i32() == 71 && parcel.data_position() == parcel.data_size(),
                  "typed reader consumes exactly its fields without replacing the native Parcel");
            const auto rejected = parcel.write(Pair{-5, 0});
            const auto* error = rejected ? nullptr : std::get_if<FormatError>(&rejected.error());
            check(error && error->rejected == -5 && error->code == FormatCode::invalid_pair(),
                  "borrowed typed dispatch preserves the codec's exact error type");
            check(native.position() == word_bytes * 4 && testing::ndk_host::live_parcels() == before + 1,
                  "borrowed typed calls acquire no owner and preserve a rejected write's cursor");
        }
        check(testing::ndk_host::live_parcels() == before + 1 && native.position() == native.size(),
              "destroying the typed frontend leaves the external Parcel alive");
    }
    check(testing::ndk_host::live_parcels() == before, "the external owner alone cleans up after typed dispatch");
}

void failures() noexcept {
    auto owner = Parcel::obtain();
    check(owner.has_value(), "obtain failure fixture");
    const Parcel parcel = owner->get();
    check(parcel.write_int(7).has_value() && parcel.set_data_position(0).has_value(), "prepare truncated pair");
    const auto truncated = parcel.read<Pair>();
    const auto* transport = truncated ? nullptr : std::get_if<TransportError>(&truncated.error());
    check(transport && transport->code == backend::ndk::os::ParcelErrorCode::out_of_bounds() && transport->position == 4,
          "codec transport failure preserves its exact typed error and cursor");
    check(parcel.data_position() == 4, "frontend does not invent codec cursor rollback");
    const auto rejected_write = parcel.write(Pair{-9, 0});
    const auto* format = rejected_write ? nullptr : std::get_if<FormatError>(&rejected_write.error());
    check(format && format->code == FormatCode::invalid_pair() && format->rejected == -9,
          "codec format failure is distinct from transport failure");
    check(parcel.data_position() == 4 && parcel.data_size() == 4, "codec validation can reject before writing");
    check(parcel.set_data_position(0).has_value() && parcel.write_int(-4).has_value() &&
          parcel.write_int(2).has_value() && parcel.set_data_position(0).has_value(), "prepare invalid formatted pair");
    const auto rejected_read = parcel.read<Pair>();
    const auto* rejected = rejected_read ? nullptr : std::get_if<FormatError>(&rejected_read.error());
    check(rejected && rejected->rejected == -4 && parcel.data_position() == 8,
          "completed wire reads retain the codec's failure position");
    const auto move_only_read = parcel.read<FailingValue>();
    check(!move_only_read && move_only_read.error().payload && *move_only_read.error().payload == 91,
          "reader error with unique payload is not copied or normalized");
    const auto move_only_write = parcel.write(FailingValue{});
    check(!move_only_write && move_only_write.error().payload && *move_only_write.error().payload == 37,
          "writer error with unique payload is not copied or normalized");
}

} // namespace

int main() noexcept {
    round_trip();
    borrowed_codec_dispatch();
    failures();
    std::printf("Parcel codec frontend: %d checks passed (genuine AOSP host Parcel)\n", checks);
}
