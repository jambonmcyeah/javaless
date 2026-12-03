#pragma once

#include "context.h"

#include <javaless/backend/backend.hpp>
#include <javaless/backend/ndk/hardware_buffer.hpp>
#include <javaless/backend/ndk/parcel.hpp>

namespace jl::backend::android17 {

struct Backend final {
    using Context = android17::Context;
    using HardwareBuffer = ndk::HardwareBuffer;
    using Parcel = ndk::Parcel;
};

static_assert(backend::Backend<Backend>);
static_assert(backend::ContextProvider<Backend>);
static_assert(backend::HardwareBufferProvider<Backend>);
static_assert(backend::ParcelProvider<Backend>);

} // namespace jl::backend::android17

namespace jl { using DefaultBackend = backend::android17::Backend; }
