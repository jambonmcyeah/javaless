#pragma once

#include <backend/ndk/os/parcel.hpp>

namespace testing::parcel {
struct Provider {
    using Parcel = backend::ndk::os::Parcel;
};
} // namespace testing::parcel

namespace backend { using DefaultBackend = testing::parcel::Provider; }
