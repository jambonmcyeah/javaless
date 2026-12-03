#include <backend/ndk/view/surface_control.hpp>
#include <android/surface_control.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

struct AHardwareBuffer {
    AHardwareBuffer_Desc description;
    int references = 1;
    std::array<std::byte, 16> pixels{};
};
struct ASurfaceControl { int references = 1; };
struct ASurfaceTransaction {
    AHardwareBuffer* buffer = nullptr;
    int fence = -1;
};

namespace {
using Native = backend::ndk::view::SurfaceControl;
using Hardware = backend::ndk::hardware::HardwareBuffer;
int checks = 0;
int failures = 0;
int live_buffers = 0;
int transaction_creates = 0;
int transaction_deletes = 0;
int applied = 0;
bool fail_create = false;
ASurfaceControl* observed_surface = nullptr;
AHardwareBuffer* compositor_buffer = nullptr;
int observed_fence = -1;
ARect observed_source{};
ARect observed_destination{};
std::int32_t observed_transform = -1;
std::int32_t observed_z = 0;
ASurfaceTransactionVisibility observed_visibility = ASURFACE_TRANSACTION_VISIBILITY_HIDE;
ASurfaceTransactionTransparency observed_transparency = ASURFACE_TRANSACTION_TRANSPARENCY_TRANSPARENT;
std::vector<int> calls;

void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", description); }
}
void require(bool condition) noexcept {
    if (!condition) { std::fputs("native surface fixture failed\n", stderr); std::exit(2); }
}

core::owned<Hardware::Fence> fence() noexcept {
    int descriptors[2];
    require(pipe(descriptors) == 0);
    close(descriptors[1]);
    return Hardware::Fence::adopt(descriptors[0]);
}

void native_submission() noexcept {
    auto allocated = Hardware::Buffer::allocate(2, 2, 1, Hardware::Format::rgba8_unorm(), {});
    require(allocated.has_value());
    auto buffer = std::move(*allocated);
    ASurfaceControl raw;
    auto owner = core::owned<Native>::adopt(Native{&raw});
    const Native borrowed = owner.get();
    check(raw.references == 1, "ordinary surface copy borrows without acquisition");
    auto ready = fence();
    const int descriptor = ready->native_handle();
    const auto submitted = borrowed.present(buffer.get(), std::move(ready), {2, 2}, 7,
        Native::Visibility::hidden(), Native::Transparency::translucent());
    check(submitted.has_value() && applied == 1 && transaction_creates == 1 && transaction_deletes == 1,
          "native wrapper submits and deletes exactly one transaction");
    check(calls == std::vector<int>{1, 2, 3, 4, 5, 6, 7, 8}, "native presentation forwards operations in transaction order");
    check(observed_surface == &raw && observed_fence == descriptor && compositor_buffer == buffer->native_handle(),
          "presentation uses exact borrowed surface/buffer and transfers exact fence descriptor");
    check(observed_source.left == 0 && observed_source.top == 0 && observed_source.right == 2 && observed_source.bottom == 2 &&
              observed_destination.right == 2 && observed_destination.bottom == 2 && observed_transform == 0,
          "native geometry receives the selected frame bounds");
    check(observed_z == 7 && observed_visibility == ASURFACE_TRANSACTION_VISIBILITY_HIDE &&
              observed_transparency == ASURFACE_TRANSACTION_TRANSPARENCY_TRANSLUCENT,
          "native wrapper preserves supplied visibility, layer, and transparency instead of choosing frontend defaults");
    check(!ready->has_fence() && fcntl(descriptor, F_GETFD) < 0 && errno == EBADF,
          "transaction consumes the transferred fence exactly once");
    buffer.reset();
    check(live_buffers == 1 && compositor_buffer->references == 1,
          "submitted buffer survives the caller's owner through the fake compositor reference");
    AHardwareBuffer_release(std::exchange(compositor_buffer, nullptr));
    check(live_buffers == 0, "compositor release completes buffer ownership");
    owner.reset();
    check(raw.references == 0 && !owner->valid(), "surface owner releases once and becomes empty");
    // borrowed expires here without dereferencing the released owner.
}

void native_failure_ownership() noexcept {
    auto allocated = Hardware::Buffer::allocate(2, 2, 1, Hardware::Format::rgba8_unorm(), {});
    require(allocated.has_value());
    auto buffer = std::move(*allocated);
    auto pending = fence();
    int descriptor = pending->native_handle();
    const auto empty = Native{}.present(buffer.get(), std::move(pending), {2, 2}, 1,
        Native::Visibility::visible(), Native::Transparency::opaque());
    check(!empty && empty.error().code == Native::Status::invalid_state() && fcntl(descriptor, F_GETFD) < 0,
          "empty-target failure consumes its owned fence");
    ASurfaceControl raw;
    const Native target{&raw};
    pending = fence();
    descriptor = pending->native_handle();
    const auto geometry = target.present(buffer.get(), std::move(pending), {0, 2}, 1,
        Native::Visibility::visible(), Native::Transparency::opaque());
    check(!geometry && geometry.error().code == Native::Status::invalid_argument() && fcntl(descriptor, F_GETFD) < 0,
          "invalid native geometry consumes fence before transaction creation");
    fail_create = true;
    pending = fence();
    descriptor = pending->native_handle();
    const auto allocation = target.present(buffer.get(), std::move(pending), {2, 2}, 1,
        Native::Visibility::visible(), Native::Transparency::opaque());
    check(!allocation && allocation.error().code == Native::Status::no_memory() && fcntl(descriptor, F_GETFD) < 0 && applied == 1,
          "injected null native transaction does not submit or leak the fence");
    fail_create = false;
}
} // namespace

extern "C" int AHardwareBuffer_allocate(const AHardwareBuffer_Desc* description, AHardwareBuffer** output) noexcept {
    *output = new AHardwareBuffer{*description};
    (*output)->description.stride = description->width;
    ++live_buffers;
    return 0;
}
extern "C" void AHardwareBuffer_acquire(AHardwareBuffer* buffer) noexcept { ++buffer->references; }
extern "C" void AHardwareBuffer_release(AHardwareBuffer* buffer) noexcept {
    if (--buffer->references == 0) { delete buffer; --live_buffers; }
}
extern "C" void AHardwareBuffer_describe(const AHardwareBuffer* buffer, AHardwareBuffer_Desc* description) noexcept {
    *description = buffer->description;
}
extern "C" int AHardwareBuffer_lock(AHardwareBuffer* buffer, std::uint64_t, std::int32_t, const ARect*, void** address) noexcept {
    *address = buffer->pixels.data(); return 0;
}
extern "C" int AHardwareBuffer_unlock(AHardwareBuffer*, std::int32_t* descriptor) noexcept {
    if (descriptor) *descriptor = -1; return 0;
}
extern "C" void ASurfaceControl_release(ASurfaceControl* surface) noexcept { --surface->references; }
extern "C" ASurfaceTransaction* ASurfaceTransaction_create() noexcept {
    ++transaction_creates;
    if (fail_create) return nullptr;
    calls.push_back(1);
    return new ASurfaceTransaction;
}
extern "C" void ASurfaceTransaction_delete(ASurfaceTransaction* transaction) noexcept {
    if (!transaction) return;
    calls.push_back(8);
    ++transaction_deletes;
    if (transaction->fence >= 0) close(transaction->fence);
    if (transaction->buffer) AHardwareBuffer_release(transaction->buffer);
    delete transaction;
}
extern "C" void ASurfaceTransaction_apply(ASurfaceTransaction* transaction) noexcept {
    calls.push_back(7);
    ++applied;
    if (compositor_buffer) AHardwareBuffer_release(compositor_buffer);
    compositor_buffer = transaction->buffer;
    AHardwareBuffer_acquire(compositor_buffer);
}
extern "C" void ASurfaceTransaction_setBuffer(ASurfaceTransaction* transaction, ASurfaceControl* surface,
        AHardwareBuffer* buffer, int descriptor) noexcept {
    calls.push_back(2);
    observed_surface = surface;
    observed_fence = descriptor;
    transaction->buffer = buffer;
    transaction->fence = descriptor;
    AHardwareBuffer_acquire(buffer);
}
extern "C" void ASurfaceTransaction_setGeometry(ASurfaceTransaction*, ASurfaceControl*, const ARect& source,
        const ARect& destination, std::int32_t transform) noexcept {
    calls.push_back(3); observed_source = source; observed_destination = destination; observed_transform = transform;
}
extern "C" void ASurfaceTransaction_setVisibility(ASurfaceTransaction*, ASurfaceControl*, ASurfaceTransactionVisibility visibility) noexcept {
    calls.push_back(4); observed_visibility = visibility;
}
extern "C" void ASurfaceTransaction_setZOrder(ASurfaceTransaction*, ASurfaceControl*, std::int32_t z_order) noexcept {
    calls.push_back(5); observed_z = z_order;
}
extern "C" void ASurfaceTransaction_setBufferTransparency(ASurfaceTransaction*, ASurfaceControl*, ASurfaceTransactionTransparency transparency) noexcept {
    calls.push_back(6); observed_transparency = transparency;
}

int main() noexcept {
    native_submission();
    native_failure_ownership();
    check(live_buffers == 0, "all native test buffer owners released");
    std::printf("surface_control_native_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
