#pragma once

#include "backend/android17/os/parcel/framework_layouts.hpp"
#include "backend/android17/os/parcel/native_parcel.hpp"

namespace backend::android17::os::detail {

// LLVM and embedded LLD are bootstrap-only dependencies. Produces a complete
// PIC ELF DSO for the current APK architecture. Scalar reads import public NDK
// AParcel functions; compound reads use a fresh NativeParcelApi after exec.
bool CompileNativeParcel(const parcel_program::Program& source,
                         NativeParcelProgram* result, std::string* error);
bool CompileNativeParcelLayouts(const FrameworkLayouts& source,
                                NativeParcelLayouts* result, std::string* error);

// The compiler's object/link boundary, also exercised by host tests. Metadata
// comes from validated reader analysis. Resolves ordinary ELF relocations and
// validates the completed DSO before publishing any executable image.
bool LinkNativeParcelObject(const std::vector<uint8_t>& object,
                            NativeParcelProgram* program, std::string* error);

}  // namespace backend::android17::os::detail
