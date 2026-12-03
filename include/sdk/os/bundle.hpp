#pragma once

#include <backend/contracts/os/parcel_codec.hpp>
#include <backend/selected.hpp>

namespace sdk::os {

// Intentional export of the selected provider's actual Bundle value. Merely
// declaring this association does not install a reader or writer; Parcel's
// typed operations independently check the provider-selected codec.
template<backend::contracts::os::BundleProvider T = backend::DefaultBackend>
using Bundle = typename T::Bundle;

} // namespace sdk::os
