#pragma once

#include <backend/ndk/os/looper.hpp>

namespace testing::looper {
struct Provider final {
    using Looper = backend::ndk::os::Looper;
};
} // namespace testing::looper

namespace backend { using DefaultBackend = testing::looper::Provider; }
