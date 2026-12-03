#include "backend/android17/graphics/runtime/graphics_bridge.hpp"

#include <backend/ndk/hardware/hardware_buffer.hpp>

#include <android/binder_parcel.h>
#include <android/surface_control.h>
#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>

namespace backend::android17::graphics::detail {
namespace {

bool fail(std::string* error, const std::string& text) {
    if (error) *error = text;
    return false;
}

// This is an intentionally private ABI boundary, pinned to android-17.0.0_r1,
// arm64/x86_64 LP64. It is not a supported NDK type or a portable C++ definition of sp.
// We never inspect Parcel, RefBase, or SurfaceControl object fields.
//
// Audited upstream contracts:
// system/core/libutils/binder/include/utils/StrongPointer.h:
//   sp<T> has exactly one T* member; default construction sets it to nullptr;
//   its destructor invokes m_ptr->decStrong(this).
// SHA256 b39e9d4ddc9fabfc088d3f96b224104dec5eaf24273abfb79143c83945ffcbf4
// frameworks/native/libs/gui/include/gui/SurfaceControl.h:
//   SurfaceControl has a single non-virtual primary base, RefBase.
// SHA256 da19411407159f3c02aa3fd7de54dcff303675e30c588b7cc56bd96aeaf0cef3
// frameworks/base/native/android/surface_control.cpp (ASurfaceControl.cpp in
// the reviewed source snapshot): public ASurfaceControl pointers reinterpret
// the same SurfaceControl pointer; acquire/release use their own matching id.
// SHA256 8407a10a7a9c9fe7bf2b75c180a51b08c73c33537bf01c9fedc4633663d25c9b
// frameworks/native/libs/binder/ndk/include_platform/android/binder_libbinder.h:
//   AParcel_viewPlatformParcel(const AParcel*) returns a borrowed const Parcel*.
// SHA256 4a9784bac4bfb857d2f1eeed529f62c158824a598a8518fecf49d3487a175d32
// URLs use https://android.googlesource.com/platform/<project>/+/
// refs/tags/android-17.0.0_r1/<path>. Symbol names were independently checked
// with an Itanium C++ ABI compiler using the declarations above.
struct PinnedSpSlot {
    void* pointer = nullptr;
    // The native sp<T> return ABI is nontrivial: AAPCS64 uses x8 for its return
    // storage, whereas x86_64 SysV uses a hidden first argument. An explicitly
    // nontrivial slot lets the compiler select the correct ABI on both. Native
    // ownership is released explicitly with the exact slot address below.
    ~PinnedSpSlot() {}
};
static_assert(sizeof(void*) == 8, "The private graphics bridge is LP64 only");
static_assert(sizeof(PinnedSpSlot) == sizeof(void*));
static_assert(alignof(PinnedSpSlot) == alignof(void*));
static_assert(std::is_standard_layout_v<PinnedSpSlot>);

struct GraphicsAbi {
    // References and this arguments use pointers on AAPCS64 and x86_64 SysV.
    using ViewParcel = const void* (*)(const AParcel*);
    using ViewMutableParcel = void* (*)(AParcel*);
    using ReadControl = int32_t (*)(const void*, PinnedSpSlot*);
    using WriteControl = int32_t (*)(void*, void*);
    using DecStrong = void (*)(const void*, const void*);
    using GetDefaultClient = PinnedSpSlot (*)();
    using ConstructString8 = void (*)(void*, const char*);
    using DestroyString8 = void (*)(void*);
    using ConstructMetadata = void (*)(void*);
    using DestroyMetadata = void (*)(void*);
    using CreateSurface = int32_t (*)(void*, const void*, uint32_t, uint32_t, int32_t,
                                      PinnedSpSlot*, int32_t, const PinnedSpSlot*,
                                      const void*, uint32_t*);

    void* binder_library = nullptr;
    void* gui_library = nullptr;
    void* utils_library = nullptr;
    ViewParcel view_parcel = nullptr;
    ViewMutableParcel view_mutable_parcel = nullptr;
    ReadControl read_control = nullptr;
    WriteControl write_control = nullptr;
    DecStrong dec_strong = nullptr;
    GetDefaultClient get_default_client = nullptr;
    ConstructString8 construct_string8 = nullptr;
    DestroyString8 destroy_string8 = nullptr;
    CreateSurface create_surface = nullptr;
    ConstructMetadata construct_metadata = nullptr;
    DestroyMetadata destroy_metadata = nullptr;
    std::string failure;
    std::string creation_failure;

    GraphicsAbi() {
#if !defined(__aarch64__) && !defined(__x86_64__)
        failure = "Private SurfaceControl ABI requires arm64-v8a or x86_64";
        return;
#endif
        binder_library = dlopen("libbinder_ndk.so", RTLD_NOW | RTLD_LOCAL);
        gui_library = dlopen("libgui.so", RTLD_NOW | RTLD_LOCAL);
        utils_library = dlopen("libutils.so", RTLD_NOW | RTLD_LOCAL);
        if (!binder_library || !gui_library || !utils_library) {
            const char* detail = dlerror();
            failure = "Private graphics libraries are not reachable in this linker namespace";
            if (detail) failure += std::string(": ") + detail;
            return;
        }
        view_parcel = reinterpret_cast<ViewParcel>(dlsym(
                binder_library, "_Z26AParcel_viewPlatformParcelPK7AParcel"));
        view_mutable_parcel = reinterpret_cast<ViewMutableParcel>(dlsym(
                binder_library, "_Z26AParcel_viewPlatformParcelP7AParcel"));
        read_control = reinterpret_cast<ReadControl>(dlsym(
                gui_library,
                "_ZN7android14SurfaceControl14readFromParcelERKNS_6ParcelEPNS_2spIS0_EE"));
        dec_strong = reinterpret_cast<DecStrong>(dlsym(
                utils_library, "_ZNK7android7RefBase9decStrongEPKv"));
        if (!view_parcel || !read_control || !dec_strong) {
            failure = "Android 17 private Parcel/SurfaceControl/RefBase symbol is missing";
        }
        write_control = reinterpret_cast<WriteControl>(dlsym(
                gui_library, "_ZN7android14SurfaceControl13writeToParcelERNS_6ParcelE"));
        get_default_client = reinterpret_cast<GetDefaultClient>(dlsym(
                gui_library, "_ZN7android21SurfaceComposerClient10getDefaultEv"));
        construct_string8 = reinterpret_cast<ConstructString8>(dlsym(
                utils_library, "_ZN7android7String8C1EPKc"));
        destroy_string8 = reinterpret_cast<DestroyString8>(dlsym(
                utils_library, "_ZN7android7String8D1Ev"));
        create_surface = reinterpret_cast<CreateSurface>(dlsym(
                gui_library,
                "_ZN7android21SurfaceComposerClient20createSurfaceCheckedERKNS_7String8EjjiPNS_2spINS_14SurfaceControlEEEiRKNS4_INS_7IBinderEEERKNS_3gui13LayerMetadataEPj"));
        construct_metadata = reinterpret_cast<ConstructMetadata>(dlsym(
                gui_library, "_ZN7android3gui13LayerMetadataC1Ev"));
        // Itanium primary vtable: offset-to-top, RTTI, COMPLETE destructor,
        // deleting destructor, then other virtual methods. Use the native
        // complete destructor; the next entry would incorrectly free storage.
        // This table order and sizeof(LayerMetadata)==48 were independently
        // verified against the tested emulator's ELF (including the deleting
        // destructor's sized-delete argument 0x30). We do not read object fields.
        auto metadata_vtable = reinterpret_cast<void**>(dlsym(
                gui_library, "_ZTVN7android3gui13LayerMetadataE"));
        if (metadata_vtable)
            destroy_metadata = reinterpret_cast<DestroyMetadata>(metadata_vtable[2]);
        if (!view_mutable_parcel || !write_control || !get_default_client ||
            !construct_string8 || !destroy_string8 || !create_surface ||
            !construct_metadata || !destroy_metadata) {
            creation_failure = "Android 17 client SurfaceControl creation/serialization symbol is missing";
        }
    }

    // Keep these process-wide handles open: SurfaceFlinger callbacks may retain
    // platform objects until after the final GraphicsBridge has been destroyed.
    bool ready() const { return failure.empty(); }
    bool canCreate() const { return ready() && creation_failure.empty(); }
};

GraphicsAbi& graphicsAbi() {
    static GraphicsAbi abi;
    return abi;
}

bool readControl(const AParcel* parcel, ASurfaceControl** result,
                 int32_t* width, int32_t* height, std::string* error) {
    *result = nullptr;
    if (!parcel) return fail(error, "Null SurfaceControl parcel");
    // android.view.SurfaceControl.writeToParcel first writes Java width,
    // height, and native-object presence. The outer AIDL presence is not here.
    int32_t present = 0;
    if (AParcel_readInt32(parcel, width) != STATUS_OK ||
        AParcel_readInt32(parcel, height) != STATUS_OK ||
        AParcel_readInt32(parcel, &present) != STATUS_OK) {
        return fail(error, "Truncated Java SurfaceControl prefix");
    }
    if (present == 0) return true;
    if (present != 1 || *width < 0 || *height < 0) {
        return fail(error, "Invalid Java SurfaceControl prefix");
    }

    GraphicsAbi& abi = graphicsAbi();
    if (!abi.ready()) return fail(error, abi.failure);
    const void* platform_parcel = abi.view_parcel(parcel);
    if (!platform_parcel) return fail(error, "AParcel has no platform Parcel view");
    PinnedSpSlot slot;
    const int32_t status = abi.read_control(platform_parcel, &slot);
    if (status == 0 && slot.pointer) {
        auto* control = reinterpret_cast<ASurfaceControl*>(slot.pointer);
        ASurfaceControl_acquire(control);
        *result = control;
    }
    // Replicate the reviewed sp destructor using exactly its ownership id.
    // ASurfaceControl_acquire above created a separate, public-API reference.
    if (slot.pointer) abi.dec_strong(slot.pointer, &slot);
    if (status != 0) return fail(error, "SurfaceControl native read failed: " + std::to_string(status));
    if (!*result) return fail(error, "SurfaceControl native reader returned no object");
    return true;
}

}  // namespace

struct GraphicsBridge::Impl {
    ASurfaceControl* parent = nullptr;
    ASurfaceControl* child = nullptr;
    int32_t width = 0;
    int32_t height = 0;
    bool client_surface = false;

    void reset() {
        if (child) {
            ASurfaceTransaction* transaction = ASurfaceTransaction_create();
            ASurfaceTransaction_setVisibility(transaction, child, ASURFACE_TRANSACTION_VISIBILITY_HIDE);
            ASurfaceTransaction_reparent(transaction, child, nullptr);
            ASurfaceTransaction_apply(transaction);
            ASurfaceTransaction_delete(transaction);
            ASurfaceControl_release(child);
            child = nullptr;
        }
        if (parent) {
            ASurfaceControl_release(parent);
            parent = nullptr;
        }
        client_surface = false;
    }

    ~Impl() { reset(); }
};

GraphicsBridge::GraphicsBridge() : impl_(std::make_unique<Impl>()) {}
GraphicsBridge::~GraphicsBridge() = default;

void GraphicsBridge::reset() { impl_->reset(); }

bool GraphicsBridge::createClientSurface(std::string* error) {
    if (impl_->client_surface && available()) return true;
    GraphicsAbi& abi = graphicsAbi();
    if (!abi.canCreate()) return fail(error, abi.ready() ? abi.creation_failure : abi.failure);
    PinnedSpSlot client = abi.get_default_client();
    if (!client.pointer) return fail(error, "SurfaceComposerClient::getDefault returned no client");
    // String8 has a single const char* member. Its allocation/refcount belongs
    // to the platform library, which supplies BOTH constructor and destructor.
    alignas(void*) std::array<std::byte, sizeof(void*)> name{};
    abi.construct_string8(name.data(), "execapp-native-window");
    // The platform's Parcelable + unordered_map object is 48 bytes/alignment8
    // in the audited LP64 ABI. Use conservative aligned storage and PLATFORM
    // constructor/destructor, without exposing its fields or using the NDK's
    // differently namespaced STL. Source/ELF evidence is retained alongside the
    // project. Metadata stays empty; WMS already owns the window attributes.
    alignas(std::max_align_t) std::array<std::byte, 256> metadata{};
    abi.construct_metadata(metadata.data());
    PinnedSpSlot control;
    PinnedSpSlot no_parent;
    // Same flag contract as Android 17 ViewRootImpl.createSurfaceControl():
    // NOT_ADD_TO_ROOT | FX_SURFACE_BLAST (buffer-state layer), initially visible.
    // WindowManager reparents this client-owned layer into the activity's tree.
    constexpr int32_t flags = 0x00008000 | 0x00040000;
    const int32_t status = abi.create_surface(client.pointer, name.data(), 0, 0, 1,
                                              &control, flags, &no_parent,
                                              metadata.data(), nullptr);
    abi.destroy_metadata(metadata.data());
    abi.destroy_string8(name.data());
    ASurfaceControl* owned = nullptr;
    if (status == 0 && control.pointer) {
        owned = reinterpret_cast<ASurfaceControl*>(control.pointer);
        ASurfaceControl_acquire(owned);
    }
    if (control.pointer) abi.dec_strong(control.pointer, &control);
    abi.dec_strong(client.pointer, &client);
    if (status != 0) return fail(error, "create client SurfaceControl failed: " + std::to_string(status));
    if (!owned) return fail(error, "create client SurfaceControl returned no layer");
    impl_->reset();
    impl_->child = owned;
    impl_->width = 0;
    impl_->height = 0;
    impl_->client_surface = true;
    return true;
}

bool GraphicsBridge::writeClientSurface(AParcel* parcel, std::string* error) const {
    if (!parcel || !impl_->client_surface || !available())
        return fail(error, "No client SurfaceControl to serialize");
    GraphicsAbi& abi = graphicsAbi();
    if (!abi.canCreate()) return fail(error, abi.ready() ? abi.creation_failure : abi.failure);
    // The caller writes the outer AIDL presence. Java SurfaceControl then
    // writes width, height, native-object presence, and the native payload.
    if (AParcel_writeInt32(parcel, impl_->width) != STATUS_OK ||
        AParcel_writeInt32(parcel, impl_->height) != STATUS_OK ||
        AParcel_writeInt32(parcel, 1) != STATUS_OK)
        return fail(error, "Could not write Java SurfaceControl prefix");
    void* platform_parcel = abi.view_mutable_parcel(parcel);
    if (!platform_parcel) return fail(error, "AParcel has no mutable platform Parcel view");
    const int32_t status = abi.write_control(impl_->child, platform_parcel);
    if (status != 0) return fail(error, "SurfaceControl native write failed: " + std::to_string(status));
    return true;
}

bool GraphicsBridge::readSurfaceControl(const AParcel* parcel, std::string* error) {
    ASurfaceControl* parent = nullptr;
    int32_t width = 0;
    int32_t height = 0;
    if (!readControl(parcel, &parent, &width, &height, error)) return false;
    if (!parent) return fail(error, "WindowManager returned a null SurfaceControl");
    ASurfaceControl* child = ASurfaceControl_create(parent, "execapp-native-content");
    if (!child) {
        ASurfaceControl_release(parent);
        return fail(error, "Could not create the native content SurfaceControl");
    }
    impl_->reset();
    impl_->parent = parent;
    impl_->child = child;
    impl_->width = width;
    impl_->height = height;
    return true;
}

bool GraphicsBridge::discardSurfaceControl(const AParcel* parcel, std::string* error) {
    ASurfaceControl* control = nullptr;
    int32_t width = 0;
    int32_t height = 0;
    if (!readControl(parcel, &control, &width, &height, error)) return false;
    if (control) ASurfaceControl_release(control);
    return true;
}

bool GraphicsBridge::available() const { return impl_->child != nullptr; }
int32_t GraphicsBridge::surfaceWidth() const { return impl_->width; }
int32_t GraphicsBridge::surfaceHeight() const { return impl_->height; }

bool GraphicsBridge::draw(int32_t width, int32_t height, const DrawFrame& draw_frame, std::string* error) noexcept {
    if (!available()) return fail(error, "No native content surface");
    if (!draw_frame) return fail(error, "No application frame callback");
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096) {
        return fail(error, "Refusing invalid or oversized frame dimensions");
    }
    using Hardware = backend::ndk::hardware::HardwareBuffer;
    Hardware::Usage usage{Hardware::UsageFlag::gpu_sampled(), Hardware::UsageFlag::composer_overlay()};
    usage.set_cpu_write(Hardware::CpuAccess::often());
    auto allocated = Hardware::Buffer::allocate(static_cast<std::uint32_t>(width),
        static_cast<std::uint32_t>(height), 1, Hardware::Format::rgba8_unorm(), usage);
    if (!allocated) return fail(error, "AHardwareBuffer_allocate failed: " +
        std::to_string(allocated.error().native_code()));
    auto buffer = std::move(*allocated);
    auto description = buffer->description();
    if (!description) return fail(error, "AHardwareBuffer_describe failed: " +
        std::to_string(description.error().native_code()));
    // This private renderer still owns its legacy Canvas policy. Check the
    // native pitch before forming its span; the NDK wrapper no longer guesses
    // an RGBA interpretation for every native CPU lock.
    constexpr auto maximum = std::numeric_limits<std::size_t>::max();
    const auto stride_pixels = static_cast<std::size_t>(description->stride_pixels);
    if (description->width != static_cast<std::uint32_t>(width) ||
        description->height != static_cast<std::uint32_t>(height) || description->layers != 1 ||
        description->format != Hardware::Format::rgba8_unorm() ||
        description->stride_pixels < description->width || stride_pixels > maximum / 4)
        return fail(error, "Unexpected hardware buffer image layout");
    const auto stride_bytes = stride_pixels * 4;
    if (description->height > maximum / stride_bytes)
        return fail(error, "Hardware buffer mapping is too large");
    auto mapped = buffer->lock(Hardware::CpuAccess::none(), Hardware::CpuAccess::often(), std::nullopt);
    if (!mapped) return fail(error, "AHardwareBuffer_lock failed: " +
        std::to_string(mapped.error().native_code()));
    auto mapping = std::move(*mapped);
    const auto bytes = std::span<std::byte>{static_cast<std::byte*>(mapping->address()),
                                           stride_bytes * description->height};
    auto canvas = sdk::graphics::Canvas::from_rgba8888(bytes, {width, height}, stride_bytes);
    if (!canvas) return fail(error, canvas.error().message);
    if (const auto drawn = draw_frame(*canvas); !drawn) {
        return fail(error, drawn.error().message);
    }
    auto unlocked = mapping.detach().unlock();
    if (!unlocked) return fail(error, "AHardwareBuffer_unlock failed: " +
        std::to_string(unlocked.error().native_code()));
    auto fence = std::move(*unlocked);

    using Transaction = std::unique_ptr<ASurfaceTransaction, decltype(&ASurfaceTransaction_delete)>;
    Transaction transaction{ASurfaceTransaction_create(), &ASurfaceTransaction_delete};
    if (!transaction) return fail(error, "Could not allocate surface transaction");
    ASurfaceTransaction_setBuffer(transaction.get(), impl_->child,
                                  buffer->native_handle(), fence.detach().detach_native_handle());
    // Transaction now owns fence. Buffers are never rewritten/reused here: each
    // frame gets a new allocation, retained by the compositor after submission.
    const ARect bounds{0, 0, width, height};
    ASurfaceTransaction_setGeometry(transaction.get(), impl_->child, bounds, bounds, 0);
    ASurfaceTransaction_setVisibility(transaction.get(), impl_->child, ASURFACE_TRANSACTION_VISIBILITY_SHOW);
    ASurfaceTransaction_setZOrder(transaction.get(), impl_->child, 1);
    ASurfaceTransaction_setBufferTransparency(transaction.get(), impl_->child, ASURFACE_TRANSACTION_TRANSPARENCY_OPAQUE);
    ASurfaceTransaction_apply(transaction.get());
    return true;
}

}  // namespace backend::android17::graphics::detail
