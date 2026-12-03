#include "backend/android17/os/bootstrap/codec_target.hpp"
#include "tools/aidl_codegen/driver.hpp"

int main(int argc, char** argv) noexcept {
    return tools::aidl::codegen::run<backend::android17::os::detail::CodecTarget>(argc, argv);
}
