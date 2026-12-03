#include "backend/android17/os/parcel/native_parcel.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

// An ordinary compiler/linker produces this test DSO. Transport and exec tests
// need no LLVM/LLD in their own process. The compiler suite tests LLVM-generated
// DSOs separately, including real C-ABI imports from the host fake NDK library.
extern "C" __attribute__((visibility("default"))) std::int32_t execapp_parcel_entry(
    const AParcel*, backend::android17::os::detail::NativeParcelFrame* frame,
    const backend::android17::os::detail::NativeParcelApi* api) noexcept {
#if defined(EXECAPP_FIXTURE_RETURN)
    (void)frame;
    (void)api;
    return EXECAPP_FIXTURE_RETURN;
#else
    using backend::android17::os::detail::NativeParcelRead;
    struct Read {
        NativeParcelRead kind;
        std::uint32_t destination;
        std::uint32_t flags;
    };
#if defined(EXECAPP_FIXTURE_CONFIGURATION)
    constexpr Read middle{NativeParcelRead::Rect, 1, backend::android17::os::detail::kNativeCaptureRect};
#else
    constexpr Read middle{NativeParcelRead::String8, 1, 0};
#endif
    constexpr std::array reads{Read{NativeParcelRead::I32, 0, 0}, middle,
                              Read{NativeParcelRead::Boolean, 0, 0}};
    for (std::size_t index = 0; index < reads.size(); ++index) {
        frame->instruction = static_cast<std::uint32_t>(index);
        ++frame->steps;
        const auto read = reads[index];
        const auto status = api->reads[static_cast<std::size_t>(read.kind)](
            frame, read.destination, read.flags);
        if (status != 0) return status;
    }
    return 0;
#endif
}
