#include <sdk/hardware/hardware_buffer.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <utility>

namespace {

// A normal SDK object is a non-owning view. Passing it by value performs no
// retain, allocation, or cleanup and does not extend the mapping's lifetime.
void clear_pixels(sdk::hardware::HardwareBuffer<>::Mapping mapping) noexcept {
    std::ranges::fill(mapping.bytes(), std::byte{0});
}

} // namespace

int main() noexcept {
    using Buffer = sdk::hardware::HardwareBuffer<>;
    using Component = backend::DefaultBackend::HardwareBuffer;
    Buffer::Configuration configuration{.width = 64, .height = 64};
    configuration.usage.set_cpu_write(Component::CpuAccess::often());
    auto allocated = Buffer::allocate(configuration);
    if (!allocated) {
        std::fputs("Hardware-buffer allocation failed\n", stderr);
        return 1;
    }
    auto buffer = std::move(*allocated); // owned<Buffer>, owns one reference.
    const Buffer view = buffer.get();
    auto mapped = view.lock_rgba8888();
    if (!mapped) {
        std::fputs("Hardware-buffer mapping failed\n", stderr);
        return 1; // buffer cleanup still runs.
    }
    auto mapping = std::move(*mapped);
    clear_pixels(mapping.get());

    // Leaving scope would synchronously unmap. Explicit completion consumes the
    // mapping owner first, then returns a separately owned release fence.
    auto fence = mapping.detach().unlock();
    if (!fence) {
        std::fputs("Hardware-buffer unlock failed\n", stderr);
        return 1;
    }
    std::puts("Cleared one RGBA hardware buffer");
    return 0; // closes any release fence, then releases the buffer reference.
}
