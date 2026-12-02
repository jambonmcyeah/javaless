#pragma once

// The artifact selects one composition header. That header includes a provider
// and declares `namespace javaless { using Backend = ...; }`. Generic frontend
// code never names a concrete implementation or includes its platform headers.
#ifndef JAVALESS_BACKEND_CONFIG
#error "Define JAVALESS_BACKEND_CONFIG to the artifact's single backend composition header"
#else
#include JAVALESS_BACKEND_CONFIG

#include <javaless/backend/contracts.hpp>

namespace javaless {
static_assert(backend::ContextBackend<Backend>,
              "The selected Backend does not satisfy the context contract");
} // namespace javaless
#endif
