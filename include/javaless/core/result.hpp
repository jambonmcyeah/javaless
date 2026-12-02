#pragma once

#include <javaless/core/build.hpp>

#include <expected>
#include <string>

namespace javaless {

enum class ErrorCode {
    invalid_argument,
    invalid_state,
    not_supported,
    permission_denied,
    platform_error,
};

struct Error {
    ErrorCode code;
    std::string message;
    int native_code = 0;
};

template <class T>
using Result = std::expected<T, Error>;

using Status = Result<void>;

} // namespace javaless
