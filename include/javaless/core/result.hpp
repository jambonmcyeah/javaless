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

// An API can name one domain error or std::variant<ErrorA, ErrorB, ...>.
// The default preserves the existing common-error contracts during migration.
template <class T, class E = Error>
using Result = std::expected<T, E>;

using Status = Result<void>;

} // namespace javaless
