#pragma once

#include <javaless/core/build.hpp>

#include <expected>

namespace javaless {

// A neutral vocabulary type: the caller selects its own error domain.
template<class Value, class ErrorType>
using Result = std::expected<Value, ErrorType>;

} // namespace javaless
