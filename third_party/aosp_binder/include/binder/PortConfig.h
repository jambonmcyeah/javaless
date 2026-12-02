// SPDX-License-Identifier: Apache-2.0
#pragma once

// The Bazel setting is exported to every dependent translation unit so public
// class layouts and the compiled library always use the same configuration.
#ifndef JAVALESS_BINDER_ENABLE_RPC
#define JAVALESS_BINDER_ENABLE_RPC 0
#endif

#if JAVALESS_BINDER_ENABLE_RPC != 0 && JAVALESS_BINDER_ENABLE_RPC != 1
#error "JAVALESS_BINDER_ENABLE_RPC must be 0 or 1"
#endif

// Android's service-side observer/PCC components are outside this selected port.
#if defined(BINDER_WITH_OBSERVERS) || defined(PCC_LOGGING)
#error "The selected Binder port does not include system-service telemetry"
#endif
