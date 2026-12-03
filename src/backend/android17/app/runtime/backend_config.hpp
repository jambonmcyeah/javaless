#pragma once

#include <backend/android17/android17.h>

// One typed provider composition for the native Android 17 runtime artifact.
namespace backend {
using DefaultBackend = android17::Android17Backend;
} // namespace backend
