#pragma once

#include <backend/contracts/os/codec.hpp>

#include <array>
#include <algorithm>
#include <memory>
#include <utility>

namespace testing::portable_codec {

inline int parcel_releases = 0;
inline int call_creations = 0;
inline int call_releases = 0;
inline int resets = 0;
inline int primitive_reads = 0;

struct Parcel final {
    using Error = core::semantic::ParcelError;
    template<class V> using Result = std::expected<V, Error>;
    int* identity = nullptr;
    static Result<core::owned<Parcel>> create() noexcept {
        auto value = std::make_unique<int>(42);
        return core::owned<Parcel>::adopt(Parcel{value.release()});
    }
    static Result<core::owned<Parcel>> from_bytes(std::span<const std::uint8_t>) noexcept;
    void release() noexcept {
        if (identity) ++parcel_releases;
        const std::unique_ptr<int> owner(std::exchange(identity, nullptr));
    }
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

// These are independent portable types and entry signatures, with no native
// headers, pointer/status ABI, or re-exports of a concrete backend's values.
struct Codec final {
    class Status final {
    public:
        static constexpr Status ok() noexcept { return Status{0}; }
        static constexpr Status invalid_argument() noexcept { return Status{1}; }
        static constexpr Status parcel_error() noexcept { return Status{2}; }
        static constexpr Status limit_exceeded() noexcept { return Status{3}; }
        static constexpr Status invalid_value() noexcept { return Status{4}; }
        static constexpr Status unsupported() noexcept { return Status{5}; }
        static constexpr Status invalid_abi() noexcept { return Status{6}; }
        static constexpr Status remote_exception() noexcept { return Status{7}; }
        static constexpr Status resource_exhausted() noexcept { return Status{8}; }
        constexpr std::int32_t diagnostic_code() const noexcept { return value_; }
        friend constexpr bool operator==(Status, Status) noexcept = default;
    private:
        explicit constexpr Status(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };
    struct Error final {
        Status code;
        std::uint32_t source_location = 0;
        std::int32_t position = -1;
        std::optional<core::semantic::ParcelError> parcel_error;
        std::int32_t exception_code = 0;
        std::int32_t service_specific_error = 0;
        std::int32_t native_status = 0;
        Error(Status status, std::string_view name) noexcept : code(status) {
            size_ = std::min(name.size(), operation_.size());
            std::copy_n(name.begin(), size_, operation_.begin());
            truncated_ = size_ < name.size();
        }
        std::string_view operation() const noexcept { return {operation_.data(), size_}; }
        bool operation_truncated() const noexcept { return truncated_; }
    private:
        std::array<char, 64> operation_{};
        std::size_t size_ = 0;
        bool truncated_ = false;
    };
    struct Limits final {
        std::size_t max_total_bytes;
        std::size_t max_string_bytes;
        std::size_t max_array_elements;
        std::size_t max_allocations;
        std::size_t max_resources;
        std::uint32_t max_depth;
        std::uint32_t max_steps;
    };
    struct Binder final {
        bool valid() const noexcept { return false; }
        void release() noexcept {}
    };
    struct Context final {
        Parcel parcel;
        Limits limits;
        Status status = Status::ok();
        std::uint32_t source_location = 0;
        std::int32_t native_detail = 0;
    };
    inline static Limits observed_limits{};
    class Call {
    public:
        constexpr Call() noexcept = default;
        static std::expected<core::owned<Call>, Error> create(Parcel parcel, Limits limits) noexcept {
            ++call_creations;
            observed_limits = limits;
            if (!parcel.identity) return std::unexpected(Error{Status::invalid_argument(), "create fake call"});
            auto context = std::make_unique<Context>(Context{parcel, limits});
            return core::owned<Call>::adopt(Call{context.release()});
        }
        bool valid() const noexcept { return context_ != nullptr; }
        std::expected<void, Error> reset() const noexcept {
            if (!valid()) return result("reset fake call");
            ++resets;
            context_->status = Status::ok();
            context_->source_location = 0;
            context_->native_detail = 0;
            return {};
        }
        std::expected<void, Error> result(std::string_view operation) const noexcept {
            if (!valid()) return std::unexpected(Error{Status::invalid_argument(), operation});
            if (context_->status == Status::ok()) return {};
            Error error{context_->status, operation};
            error.source_location = context_->source_location;
            error.native_status = context_->native_detail;
            return std::unexpected(error);
        }
        Limits limits() const noexcept { return context_ ? context_->limits : Limits{}; }
        void location(std::uint32_t value) const noexcept {
            if (context_ && context_->status == Status::ok()) context_->source_location = value;
        }
        std::expected<void, Error> fail(Status code, std::uint32_t location, std::int32_t detail) const noexcept {
            if (context_ && context_->status == Status::ok()) {
                context_->status = code == Status::ok() ? Status::invalid_argument() : code;
                context_->source_location = location;
                context_->native_detail = detail;
            }
            return result("fake failure");
        }
        std::expected<std::int32_t, Error> read_i32() const noexcept {
            if (auto status = result("fake read"); !status) return std::unexpected(std::move(status.error()));
            ++primitive_reads;
            return *context_->parcel.identity;
        }
        std::expected<void, Error> write_i32(std::int32_t value) const noexcept {
            if (auto status = result("fake write"); !status) return status;
            *context_->parcel.identity = value;
            return {};
        }
        std::expected<std::int8_t, Error> read_i8() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_i8(std::int8_t) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::uint16_t, Error> read_u16() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_u16(std::uint16_t) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::int64_t, Error> read_i64() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_i64(std::int64_t) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<bool, Error> read_bool() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_bool(bool) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<float, Error> read_f32() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_f32(float) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<double, Error> read_f64() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_f64(double) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::optional<std::string_view>, Error> read_string() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_string(std::optional<std::string_view>) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::optional<std::string_view>, Error> read_string8() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_string8(std::optional<std::string_view>) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::optional<std::string_view>, Error> copy_string(std::optional<std::string_view>) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::optional<std::span<const std::int8_t>>, Error> read_i8_array() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_i8_array(std::optional<std::span<const std::int8_t>>) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::optional<std::span<const std::int32_t>>, Error> read_i32_array() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_i32_array(std::optional<std::span<const std::int32_t>>) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::optional<std::span<const std::int64_t>>, Error> read_i64_array() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_i64_array(std::optional<std::span<const std::int64_t>>) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::optional<std::span<const float>>, Error> read_f32_array() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_f32_array(std::optional<std::span<const float>>) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::optional<std::span<const double>>, Error> read_f64_array() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_f64_array(std::optional<std::span<const double>>) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::optional<std::span<const std::optional<std::string_view>>>, Error> read_string_array() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_string_array(std::optional<std::span<const std::optional<std::string_view>>>) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<Binder, Error> read_binder() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_binder(Binder) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::int32_t, Error> read_parcel_fd() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_parcel_fd(std::int32_t) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> read_status() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> write_status() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::int32_t, Error> position() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<std::int32_t, Error> remaining() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> seek(std::int32_t) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> enter() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> leave() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> step() const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void*, Error> allocate(std::uint64_t, std::uint64_t, std::uint32_t) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void, Error> check_count(std::int32_t, std::uint32_t) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        std::expected<void*, Error> retain(std::size_t, std::uint32_t) const noexcept {
            auto rejected = fail(Status::unsupported(), 0, 0);
            return std::unexpected(std::move(rejected.error()));
        }
        void release() noexcept {
            if (context_) ++call_releases;
            const std::unique_ptr<Context> owner(std::exchange(context_, nullptr));
        }
    private:
        explicit Call(Context* context) noexcept : context_(context) {}
        Context* context_ = nullptr;
    };
};

struct Provider final {
    using Parcel = portable_codec::Parcel;
    using Codec = portable_codec::Codec;
};

} // namespace testing::portable_codec

namespace backend { using DefaultBackend = testing::portable_codec::Provider; }
