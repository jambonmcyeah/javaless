#pragma once

#include <backend/android17/view/input_channel.hpp>

namespace input_fixture {
struct Provider final {
    using InputChannel = backend::android17::view::InputChannel;
};
} // namespace input_fixture

namespace backend { using DefaultBackend = input_fixture::Provider; }
