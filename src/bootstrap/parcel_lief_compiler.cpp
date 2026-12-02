#include "bootstrap/parcel_compiler.h"

namespace execapp {

bool CompileParcelReader(LiefCatalog& catalog, const ParcelCompileResolver& resolver,
                         const SnapshotMethod& method, SnapshotObjectId receiver,
                         CompiledParcelReader* result, std::string* error) {
    ParcelBytecodeSource source;
    source.find_method = [&](const SnapshotMethod& key, ReaderMethod* value, std::string* why) {
        return catalog.FindMethod(key, value, why);
    };
    source.method_reference = [&](uint32_t unit, uint32_t index, SnapshotMethod* value,
                                  std::string* why) {
        return catalog.MethodReference(unit, index, value, why);
    };
    source.field_reference = [&](uint32_t unit, uint32_t index, SnapshotField* value,
                                 std::string* why) {
        return catalog.FieldReference(unit, index, value, why);
    };
    source.type_reference = [&](uint32_t unit, uint32_t index, std::string* value,
                                std::string* why) {
        return catalog.TypeReference(unit, index, value, why);
    };
    source.instruction_size = LiefCatalog::InstructionSize;
    return CompileParcelReader(source, resolver, method, receiver, result, error);
}

}  // namespace execapp
