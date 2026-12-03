#pragma once

// This header is the single artifact configuration boundary. Each frontend
// consumes its own concept, so a Parcel-only provider need not implement Context.
#ifndef JAVALESS_BACKEND_CONFIG
#error "Define JAVALESS_BACKEND_CONFIG to a header declaring backend::DefaultBackend"
#else
#include JAVALESS_BACKEND_CONFIG
#endif
