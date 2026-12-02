#pragma once

#include <javaless/backend/selected.hpp>
#include <javaless/core/result.hpp>
#include <javaless/core/semantic.hpp>

namespace javaless {

template<class T = Backend>
using ErrorCode = semantic::ErrorCode<semantic::FrontendDomain<T>>;

template<class T = Backend>
using Error = semantic::Error<semantic::FrontendDomain<T>>;

template<class T = Backend>
using Status = Result<void, Error<T>>;

} // namespace javaless
