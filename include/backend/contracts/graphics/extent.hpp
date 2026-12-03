#pragma once

#include <core/build.hpp>

#include <concepts>
#include <cstdint>

namespace backend::contracts::graphics {

template<class Value>
concept Extent = requires(Value& value) {
    { value.width } -> std::same_as<std::int32_t&>;
    { value.height } -> std::same_as<std::int32_t&>;
};

} // namespace backend::contracts::graphics
