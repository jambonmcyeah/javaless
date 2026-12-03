#pragma once

#include <backend/contracts/os/codec.hpp>
#include <core/owned.hpp>
#include <core/parcel_semantics.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>
#include <span>
#include <utility>

struct AIBinder;

namespace backend::ndk::os { class Parcel; }

namespace backend::ndk::os {

namespace detail { struct CodecCallState; }

// Native ownership, bounded storage and Parcel operations. Public defaults and
// configuration policy live in sdk::os::Codec. Each value has one owning scope.
struct Codec final {
    class Call;

    class [[clang::trivial_abi]] Status final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Status ok() noexcept { return Status(0); }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_argument() noexcept { return Status(-1); }
        [[nodiscard, clang::always_inline]] static constexpr Status parcel_error() noexcept { return Status(-2); }
        [[nodiscard, clang::always_inline]] static constexpr Status limit_exceeded() noexcept { return Status(-3); }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_value() noexcept { return Status(-4); }
        [[nodiscard, clang::always_inline]] static constexpr Status unsupported() noexcept { return Status(-5); }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_abi() noexcept { return Status(-6); }
        [[nodiscard, clang::always_inline]] static constexpr Status remote_exception() noexcept { return Status(-7); }
        [[nodiscard, clang::always_inline]] static constexpr Status resource_exhausted() noexcept { return Status(-8); }
        [[nodiscard, clang::always_inline]] constexpr std::int32_t diagnostic_code() const noexcept { return value_; }
        [[clang::always_inline]] friend constexpr bool operator==(Status, Status) noexcept = default;

    private:
        friend class Call;
        explicit constexpr Status(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };

    struct Error {
        static constexpr std::size_t max_operation_bytes = 256;

        Error(Status code_value, std::string_view operation_name,
                   std::uint32_t location = 0, std::int32_t byte_position = -1,
                   std::optional<core::semantic::ParcelError> parcel = std::nullopt,
                   std::int32_t exception = 0, std::int32_t service_error = 0,
                   std::int32_t native = 0) noexcept
            : code(code_value), source_location(location), position(byte_position),
              parcel_error(parcel), exception_code(exception), service_specific_error(service_error),
              native_status(native) {
            operation_size_ = operation_name.size() < max_operation_bytes ? operation_name.size() : max_operation_bytes;
            for (std::size_t index = 0; index < operation_size_; ++index) operation_[index] = operation_name[index];
            operation_truncated_ = operation_name.size() > max_operation_bytes;
        }

        // The diagnostic owns its bounded operation name, including when reporting
        // resource exhaustion. Neither constructing nor copying it allocates.
        [[nodiscard, clang::always_inline]] std::string_view operation() const noexcept {
            return {operation_.data(), operation_size_};
        }
        [[nodiscard, clang::always_inline]] bool operation_truncated() const noexcept { return operation_truncated_; }

        Status code;
        std::uint32_t source_location = 0;
        std::int32_t position = -1;
        std::optional<core::semantic::ParcelError> parcel_error = std::nullopt;
        std::int32_t exception_code = 0;
        std::int32_t service_specific_error = 0;
        std::int32_t native_status = 0;

    private:
        std::array<char, max_operation_bytes> operation_{};
        std::size_t operation_size_ = 0;
        bool operation_truncated_ = false;
    };

    struct Limits {
        // All retained storage requested by allocate/retain, including decoded
        // data, terminators, view descriptors and frontend ABI wrappers. Temporary
        // NDK conversion buffers and vector capacity are not retained storage;
        // allocation/resource counts bound that separate container bookkeeping.
        std::size_t max_total_bytes;
        std::size_t max_string_bytes;
        std::size_t max_array_elements;
        std::size_t max_allocations;
        std::size_t max_resources;
        std::uint32_t max_depth;
        std::uint32_t max_steps;
    };

    class [[clang::trivial_abi]] Binder final {
    public:
        constexpr Binder() noexcept = default;
        [[nodiscard, clang::always_inline]] static Binder borrow(AIBinder* binder) noexcept { return Binder{binder}; }
        [[nodiscard, clang::always_inline]] bool valid() const noexcept { return binder_ != nullptr; }
        [[nodiscard, clang::always_inline]] AIBinder* native_handle() const noexcept { return binder_; }
        void release() noexcept;
    private:
        explicit Binder(AIBinder* binder) noexcept : binder_(binder) {}
        AIBinder* binder_ = nullptr;
    };

    // The owner releases decoded storage and acquired native resources, never
    // the borrowed Parcel. Copies retain identity only; failure and reset
    // invalidate decoded views without rolling back cursor or Parcel data.
    class [[clang::trivial_abi]] Call final {
    public:
        constexpr Call() noexcept = default;
        [[nodiscard]] static std::expected<core::owned<Call>, Error> create(Parcel parcel, Limits limits) noexcept;
        [[nodiscard, clang::always_inline]] bool valid() const noexcept { return call_ != nullptr; }
        [[nodiscard]] Limits limits() const noexcept;
        [[nodiscard]] std::expected<void, Error> reset() const noexcept;
        [[nodiscard]] std::expected<void, Error> result(std::string_view operation) const noexcept;
        [[nodiscard]] std::expected<void, Error> fail(Status status, std::uint32_t location,
            std::int32_t native_detail) const noexcept;
        void location(std::uint32_t value) const noexcept;
        [[nodiscard]] std::expected<std::int32_t, Error> position() const noexcept;
        [[nodiscard]] std::expected<std::int32_t, Error> remaining() const noexcept;
        [[nodiscard]] std::expected<void, Error> seek(std::int32_t value) const noexcept;
        [[nodiscard]] std::expected<void, Error> enter() const noexcept;
        [[nodiscard]] std::expected<void, Error> leave() const noexcept;
        [[nodiscard]] std::expected<void, Error> step() const noexcept;
        [[nodiscard]] std::expected<void*, Error> allocate(std::uint64_t count, std::uint64_t size,
            std::uint32_t alignment) const noexcept;
        [[nodiscard]] std::expected<void*, Error> retain(std::size_t bytes, std::uint32_t alignment) const noexcept;
        [[nodiscard]] std::expected<void, Error> check_count(std::int32_t count, std::uint32_t size) const noexcept;
        [[nodiscard]] std::expected<std::int8_t, Error> read_i8() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_i8(std::int8_t value) const noexcept;
        [[nodiscard]] std::expected<std::uint16_t, Error> read_u16() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_u16(std::uint16_t value) const noexcept;
        [[nodiscard]] std::expected<std::int32_t, Error> read_i32() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_i32(std::int32_t value) const noexcept;
        [[nodiscard]] std::expected<std::int64_t, Error> read_i64() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_i64(std::int64_t value) const noexcept;
        [[nodiscard]] std::expected<bool, Error> read_bool() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_bool(bool value) const noexcept;
        [[nodiscard]] std::expected<float, Error> read_f32() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_f32(float value) const noexcept;
        [[nodiscard]] std::expected<double, Error> read_f64() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_f64(double value) const noexcept;
        [[nodiscard]] std::expected<std::optional<std::string_view>, Error> read_string() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_string(std::optional<std::string_view> value) const noexcept;
        [[nodiscard]] std::expected<std::optional<std::string_view>, Error> read_string8() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_string8(std::optional<std::string_view> value) const noexcept;
        [[nodiscard]] std::expected<std::optional<std::string_view>, Error> copy_string(std::optional<std::string_view> value) const noexcept;
        [[nodiscard]] std::expected<std::optional<std::span<const std::int8_t>>, Error> read_i8_array() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_i8_array(std::optional<std::span<const std::int8_t>> value) const noexcept;
        [[nodiscard]] std::expected<std::optional<std::span<const std::int32_t>>, Error> read_i32_array() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_i32_array(std::optional<std::span<const std::int32_t>> value) const noexcept;
        [[nodiscard]] std::expected<std::optional<std::span<const std::int64_t>>, Error> read_i64_array() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_i64_array(std::optional<std::span<const std::int64_t>> value) const noexcept;
        [[nodiscard]] std::expected<std::optional<std::span<const float>>, Error> read_f32_array() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_f32_array(std::optional<std::span<const float>> value) const noexcept;
        [[nodiscard]] std::expected<std::optional<std::span<const double>>, Error> read_f64_array() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_f64_array(std::optional<std::span<const double>> value) const noexcept;
        [[nodiscard]] std::expected<std::optional<std::span<const std::optional<std::string_view>>>, Error>
            read_string_array() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_string_array(
            std::optional<std::span<const std::optional<std::string_view>>> value) const noexcept;
        [[nodiscard]] std::expected<Binder, Error> read_binder() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_binder(Binder value) const noexcept;
        [[nodiscard]] std::expected<std::int32_t, Error> read_parcel_fd() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_parcel_fd(std::int32_t value) const noexcept;
        [[nodiscard]] std::expected<void, Error> read_status() const noexcept;
        [[nodiscard]] std::expected<void, Error> write_status() const noexcept;
        void release() noexcept;
    private:
        explicit Call(detail::CodecCallState* call) noexcept : call_(call) {}
        [[nodiscard]] std::expected<void, Error> checked(std::int32_t status, std::string_view operation) const noexcept;
        detail::CodecCallState* call_ = nullptr;
    };
};

static_assert(contracts::os::Codec::Status<Codec::Status>);
static_assert(contracts::os::Codec::Error<Codec::Error>);
static_assert(contracts::os::Codec::Limits<Codec::Limits>);
static_assert(contracts::os::Codec::Call<Codec::Call, Codec>);
static_assert(sizeof(Codec::Call) == sizeof(void*));
static_assert(sizeof(core::owned<Codec::Call>) == sizeof(void*));

} // namespace backend::ndk::os
