#pragma once

#include "backend/android17/os/bootstrap/framework/framework_snapshot_types.hpp"
#include "backend/common/os/bootstrap/dex/dex_catalog.hpp"
#include "backend/android17/os/parcel/parcel_program.hpp"

#include <functional>
#include <string>
#include <vector>

namespace backend::android17::os::detail {

// Metadata/bytecode adapter. Production supplies these exclusively through
// AOSP libdexfile; the separate interface lets host tests exercise semantic
// compilation with small instruction fixtures. Both paths use the same bounded
// AOSP instruction decoder, with no fixture-supplied instruction boundaries.
struct ParcelBytecodeSource {
    std::function<bool(const backend::common::os::detail::SnapshotMethod&, backend::common::os::detail::ReaderMethod*, std::string*)> find_method;
    std::function<bool(uint32_t, uint32_t, backend::common::os::detail::SnapshotMethod*, std::string*)> method_reference;
    std::function<bool(uint32_t, uint32_t, backend::common::os::detail::SnapshotField*, std::string*)> field_reference;
    std::function<bool(uint32_t, uint32_t, std::string*, std::string*)> type_reference;
};

// All callbacks are bootstrap-only. Object handles are used for resolution,
// never encoded in the native program or carried across exec.
struct ParcelCompileResolver {
    std::function<bool(const backend::common::os::detail::SnapshotField&, SnapshotObjectId, SnapshotValue*, std::string*)>
        read_field;
    std::function<bool(const backend::common::os::detail::SnapshotMethod&, SnapshotValue*, std::string*)> read_static;
    std::function<bool(SnapshotObjectId, const backend::common::os::detail::SnapshotMethod&, backend::common::os::detail::SnapshotMethod*, std::string*)>
        resolve_virtual;
    std::function<bool(const backend::common::os::detail::SnapshotMethod&, const std::string&, SnapshotMetadata*, std::string*)>
        resolve_class;
    std::function<bool(SnapshotObjectId, const backend::common::os::detail::SnapshotMethod&, SnapshotMetadata*, std::string*)>
        read_class_metadata;
};

struct CompiledParcelReader {
    parcel_program::Program program;
    std::vector<std::string> source_methods;
    std::vector<std::string> resolved_constants;
};

// Compile successful, bounded Parcel-reader control flow, not arbitrary Java.
// The receiver denotes the real framework object used only before exec for
// resolving static gates and concrete helper dispatch. No OEM field names or
// model/build fingerprints select a schema.
bool CompileParcelReader(backend::common::os::detail::DexCatalog& catalog, const ParcelCompileResolver& resolver,
                         const backend::common::os::detail::SnapshotMethod& method, SnapshotObjectId receiver,
                         CompiledParcelReader* result, std::string* error);
bool CompileParcelReader(const ParcelBytecodeSource& source,
                         const ParcelCompileResolver& resolver,
                         const backend::common::os::detail::SnapshotMethod& method, SnapshotObjectId receiver,
                         CompiledParcelReader* result, std::string* error);

}  // namespace backend::android17::os::detail
