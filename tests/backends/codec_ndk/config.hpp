#pragma once

#include <backend/ndk/os/codec.hpp>
#include <backend/ndk/os/parcel.hpp>

namespace testing::codec_ndk {
struct Provider final {
    using Parcel = backend::ndk::os::Parcel;
    using Codec = backend::ndk::os::Codec;
};
} // namespace testing::codec_ndk

namespace backend { using DefaultBackend = testing::codec_ndk::Provider; }
