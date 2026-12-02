#pragma once

#include <javaless/backend/selected.hpp>
#include <javaless/core/semantic.hpp>

namespace javaless::os {

// These values report implemented operations, not a grant of OS permission.
template<class T = Backend>
using Capability = semantic::Capability<semantic::FrontendDomain<T>>;

template<class T = Backend>
using Capabilities = semantic::Capabilities<semantic::FrontendDomain<T>>;

} // namespace javaless::os
