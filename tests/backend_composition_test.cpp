#include <backend/android17/android17.h>
#include <backend/contracts/backend.hpp>
#include <backend/ndk/ndk.h>
#include <sdk/hardware/hardware_buffer.hpp>
#include <sdk/media/audio.hpp>
#include <sdk/os/bundle.hpp>
#include <sdk/os/looper.hpp>
#include <sdk/os/parcel.hpp>

#include <concepts>
#include <optional>

namespace {

using Native = backend::ndk::NdkBackend;
using Android = backend::android17::Android17Backend;

struct AudioOnly {
    using Audio = backend::ndk::media::Audio;
};

struct LooperOnly {
    using Looper = backend::ndk::os::Looper;
};

static_assert(backend::contracts::Backend<Native>);
static_assert(backend::contracts::Backend<Android>);
static_assert(backend::contracts::Backend<AudioOnly>);
static_assert(backend::contracts::Backend<LooperOnly>);
static_assert(backend::contracts::os::Looper::Provider<LooperOnly>);
static_assert(!backend::contracts::media::Audio::Provider<LooperOnly>);
static_assert(!backend::contracts::os::ParcelProvider<LooperOnly>);
static_assert(backend::contracts::media::Audio::Provider<AudioOnly>);
static_assert(!backend::contracts::os::ParcelProvider<AudioOnly>);
static_assert(!backend::contracts::hardware::HardwareBufferProvider<AudioOnly>);

static_assert(backend::contracts::media::Audio::Provider<Native>);
static_assert(backend::contracts::os::Looper::Provider<Native>);
static_assert(backend::contracts::os::Looper::Provider<Android>);
static_assert(backend::contracts::hardware::HardwareBufferProvider<Native>);
static_assert(backend::contracts::os::ParcelProvider<Native>);
static_assert(!backend::contracts::content::ContextProvider<Native>);
static_assert(!backend::contracts::content::ContextProvider<Android>);
static_assert(!backend::contracts::os::BundleProvider<Native>);
static_assert(backend::contracts::os::BundleProvider<Android>);

using NullableBundle = std::optional<core::BundleData>;
static_assert(backend::contracts::os::ParcelReadable<NullableBundle, Android>);
static_assert(!backend::contracts::os::ParcelWritable<NullableBundle, Android>);
static_assert(!backend::contracts::os::ParcelReadable<NullableBundle, Native>);

static_assert(std::same_as<backend::DefaultBackend, Android>);
static_assert(std::same_as<sdk::os::Bundle<>, core::BundleData>);
static_assert(std::same_as<Native::Parcel, backend::ndk::os::Parcel>);
static_assert(std::same_as<Native::Audio, backend::ndk::media::Audio>);
static_assert(std::same_as<Native::Looper, backend::ndk::os::Looper>);
static_assert(std::same_as<Native::HardwareBuffer,
                           backend::ndk::hardware::HardwareBuffer>);
static_assert(core::Reference<sdk::os::Parcel<>>);
static_assert(core::Reference<sdk::hardware::HardwareBuffer<>>);
static_assert(core::Reference<sdk::media::Audio<>::Stream>);
static_assert(core::Reference<sdk::os::Looper<>>);
static_assert(core::Reference<sdk::os::Looper<LooperOnly>>);

} // namespace

// All checks above validate the composition without invoking platform APIs.
int main() noexcept { return 0; }
