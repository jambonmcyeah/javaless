#pragma once
#include <cstdint>
struct AIBinder;
struct AParcel;
using binder_status_t = std::int32_t;
using transaction_code_t = std::uint32_t;
using binder_flags_t = std::uint32_t;
inline constexpr binder_status_t STATUS_OK = 0;
inline constexpr binder_flags_t FLAG_ONEWAY = 1;
extern "C" {
binder_status_t AIBinder_prepareTransaction(AIBinder*, AParcel**) noexcept;
binder_status_t AIBinder_transact(AIBinder*, transaction_code_t, AParcel**, AParcel**, binder_flags_t) noexcept;
}
