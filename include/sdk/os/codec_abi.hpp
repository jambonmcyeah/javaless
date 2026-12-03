#pragma once

#include <sdk/os/codec.hpp>
#include <sdk/os/codec_abi.h>

#include <expected>
#include <string_view>
#include <utility>

namespace sdk::os {

// One ABI implementation is compiled with the artifact's selected provider.
// Generated C entry points consume this frontend adapter; ordinary C++ users
// can use Codec<T> directly. No platform pointer crosses the C boundary.
class CodecAbi final {
    using Native = typename backend::DefaultBackend::Codec;

public:
    class [[clang::trivial_abi]] Call final {
    public:
        constexpr Call() noexcept = default;
        [[nodiscard]] static std::expected<core::owned<Call>, typename Native::Error> create(
            Parcel<> parcel, Codec<>::Configuration configuration = {}) noexcept;
        [[nodiscard, clang::always_inline]] bool valid() const noexcept { return call_ != nullptr; }
        [[nodiscard, clang::always_inline]] codec_call* c_handle() const noexcept { return call_; }
        [[nodiscard]] std::expected<void, typename Native::Error> reset() const noexcept;
        [[nodiscard]] std::expected<void, typename Native::Error> result(std::string_view operation) const noexcept;
        void release() noexcept;

        template<backend::contracts::os::Codec::Payload Value>
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> invoke(
            codec_status (*entry)(codec_call*, Value*) noexcept, Value& value,
            std::string_view operation) const noexcept {
            if (auto previous = result(operation); !previous) return previous;
            // Capture the name before an entry can invalidate decoded storage.
            typename Native::Error diagnostic{Native::Status::ok(), operation};
            const auto status = entry ? entry(call_, &value) :
                codec_v1_fail(call_, CODEC_INVALID_ABI, 0);
            return checked(status, std::move(diagnostic));
        }

    private:
        explicit Call(codec_call* call) noexcept : call_(call) {}
        [[nodiscard]] std::expected<void, typename Native::Error> checked(
            codec_status status, typename Native::Error diagnostic) const noexcept;
        codec_call* call_ = nullptr;
    };
};

static_assert(core::Reference<CodecAbi::Call>);
static_assert(sizeof(CodecAbi::Call) == sizeof(void*));
static_assert(sizeof(core::owned<CodecAbi::Call>) == sizeof(void*));

} // namespace sdk::os
