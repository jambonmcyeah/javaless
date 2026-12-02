#pragma once

#include "bootstrap/framework_snapshot_types.h"
#include "bootstrap/lief_catalog.h"
#include "common/parcel_program.h"

#include <functional>
#include <string>
#include <vector>

namespace execapp {

// Metadata/bytecode adapter. Production supplies these exclusively through
// LIEF; the separate interface lets host tests exercise semantic compilation
// with small instruction fixtures without inventing a second DEX file parser.
struct ParcelBytecodeSource {
    std::function<bool(const SnapshotMethod&, ReaderMethod*, std::string*)> find_method;
    std::function<bool(uint32_t, uint32_t, SnapshotMethod*, std::string*)> method_reference;
    std::function<bool(uint32_t, uint32_t, SnapshotField*, std::string*)> field_reference;
    std::function<bool(uint32_t, uint32_t, std::string*, std::string*)> type_reference;
    std::function<size_t(const std::vector<uint8_t>&, size_t)> instruction_size;
};

// All callbacks are bootstrap-only. Object handles are used for resolution,
// never encoded in the native program or carried across exec.
struct ParcelCompileResolver {
    std::function<bool(const SnapshotField&, SnapshotObjectId, SnapshotValue*, std::string*)>
        read_field;
    std::function<bool(const SnapshotMethod&, SnapshotValue*, std::string*)> read_static;
    std::function<bool(SnapshotObjectId, const SnapshotMethod&, SnapshotMethod*, std::string*)>
        resolve_virtual;
    std::function<bool(const SnapshotMethod&, const std::string&, SnapshotMetadata*, std::string*)>
        resolve_class;
    std::function<bool(SnapshotObjectId, const SnapshotMethod&, SnapshotMetadata*, std::string*)>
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
bool CompileParcelReader(LiefCatalog& catalog, const ParcelCompileResolver& resolver,
                         const SnapshotMethod& method, SnapshotObjectId receiver,
                         CompiledParcelReader* result, std::string* error);
bool CompileParcelReader(const ParcelBytecodeSource& source,
                         const ParcelCompileResolver& resolver,
                         const SnapshotMethod& method, SnapshotObjectId receiver,
                         CompiledParcelReader* result, std::string* error);

}  // namespace execapp
