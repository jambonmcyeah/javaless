#pragma once

#include "backend/android17/os/parcel/native_parcel.hpp"
#include "backend/android17/os/bootstrap/discovery_progress.hpp"

#include <jni.h>

#include <string>
#include <vector>

namespace backend::android17::os::detail {

// Bootstrap-only discovery for the two currently supported framework payloads:
// ApplicationInfo (without its outer squash word) and Configuration. Resolves
// the installed boot classpath through AOSP libdexfile, then checks the same native reader
// against actual, independent default, and copy objects' public Parcel writers.
// All JNI references and DEX objects are destroyed before this call returns.
// LLVM compiles the discovered operations before the writer probes run. Both
// the bounded reference reader and the generated native function must agree.
// Only machine code and plain metadata are returned for the exec handoff.
bool DiscoverFrameworkLayouts(JNIEnv* env, jobject context, NativeParcelLayouts* layouts,
                              std::vector<std::string>* diagnostics, std::string* error,
                              DiscoveryObserver observer = {});

}  // namespace backend::android17::os::detail
