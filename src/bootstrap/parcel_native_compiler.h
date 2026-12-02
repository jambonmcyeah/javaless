#pragma once

#include "common/framework_layouts.h"
#include "common/native_parcel.h"

namespace execapp {

// LLVM is a bootstrap-only dependency. Produces a single position-independent,
// relocation-free native function for the current APK architecture. Generated
// calls use the replacement process's NativeParcelApi, never saved addresses.
bool CompileNativeParcel(const parcel_program::Program& source,
                         NativeParcelProgram* result, std::string* error);
bool CompileNativeParcelLayouts(const FrameworkLayouts& source,
                                NativeParcelLayouts* result, std::string* error);

// The compiler's object-emission boundary, also exercised independently by
// host tests. Metadata is supplied by the validated reader analysis. Accepts
// exactly the designated native function and publishes no partial text.
bool ExtractNativeParcelObject(const std::vector<uint8_t>& object,
                               NativeParcelProgram* program, std::string* error);

}  // namespace execapp
