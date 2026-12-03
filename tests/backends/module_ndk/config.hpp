#pragma once

#include <backend/ndk/os/module_loader.hpp>

namespace testing::module {

struct Provider final {
    using ModuleLoader = backend::ndk::os::ModuleLoader;
};

} // namespace testing::module

namespace backend { using DefaultBackend = testing::module::Provider; }
