#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>
#include <javaless/core/result.hpp>
#include <javaless/core/semantic.hpp>

namespace jl {

template<backend::Backend T = DefaultBackend>
using ErrorCode = semantic::ErrorCode<semantic::FrontendDomain<T>>;

template<backend::Backend T = DefaultBackend>
using Error = semantic::Error<semantic::FrontendDomain<T>>;

template<backend::Backend T = DefaultBackend>
using Status = Result<void, Error<T>>;

} // namespace jl
