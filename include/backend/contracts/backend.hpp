#pragma once

#include <backend/contracts/content/context.hpp>
#include <backend/contracts/hardware/hardware_buffer.hpp>
#include <backend/contracts/media/audio.hpp>
#include <backend/contracts/os/codec.hpp>
#include <backend/contracts/os/module_loader.hpp>
#include <backend/contracts/os/parcel.hpp>

namespace backend::contracts {

// A provider declares the components it supplies. Each frontend checks its own
// component; an unrelated missing or invalid alias does not disable a valid one.
// An empty provider supplies no usable component and is not a Backend.
template<class Provider>
concept Backend = content::ContextProvider<Provider> ||
    hardware::HardwareBufferProvider<Provider> || os::ParcelProvider<Provider> ||
    media::Audio::Provider<Provider> || os::Codec::Provider<Provider> || os::ModuleLoader::Provider<Provider>;

} // namespace backend::contracts
