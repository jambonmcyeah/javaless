#include "backend/android17/os/bootstrap/parcel/parcel_compiler.hpp"

#include <expected>
#include <string>
#include <utility>

namespace backend::android17::os::detail {
namespace {

// Keep the existing semantic compiler callback contract at this boundary; the
// verified DEX catalog itself returns owned values with std::expected errors.
template <typename Value>
[[nodiscard]] bool publish(std::expected<Value, std::string> result,
                           Value* output, std::string* error) {
    if (!result) {
        if (error) *error = std::move(result.error());
        return false;
    }
    if (error) error->clear();
    *output = std::move(*result);
    return true;
}

}  // namespace

bool CompileParcelReader(backend::common::os::detail::DexCatalog& catalog, const ParcelCompileResolver& resolver,
                         const backend::common::os::detail::SnapshotMethod& method, SnapshotObjectId receiver,
                         CompiledParcelReader* result, std::string* error) {
    ParcelBytecodeSource source;
    source.find_method = [&](const backend::common::os::detail::SnapshotMethod& key, backend::common::os::detail::ReaderMethod* value, std::string* why) {
        return publish(catalog.find_method(key), value, why);
    };
    source.method_reference = [&](std::uint32_t unit, std::uint32_t index,
                                  backend::common::os::detail::SnapshotMethod* value, std::string* why) {
        return publish(catalog.method_reference(unit, index), value, why);
    };
    source.field_reference = [&](std::uint32_t unit, std::uint32_t index,
                                 backend::common::os::detail::SnapshotField* value, std::string* why) {
        return publish(catalog.field_reference(unit, index), value, why);
    };
    source.type_reference = [&](std::uint32_t unit, std::uint32_t index,
                                std::string* value, std::string* why) {
        return publish(catalog.type_reference(unit, index), value, why);
    };
    return CompileParcelReader(source, resolver, method, receiver, result, error);
}

}  // namespace backend::android17::os::detail
