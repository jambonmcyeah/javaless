#pragma once

#include <android/binder_parcel.h>

using transaction_code_t = std::uint32_t;
using binder_flags_t = std::uint32_t;

extern "C" {
binder_status_t AIBinder_prepareTransaction(AIBinder*, AParcel**) noexcept;
binder_status_t AIBinder_transact(AIBinder*, transaction_code_t, AParcel**, AParcel**, binder_flags_t) noexcept;
}
