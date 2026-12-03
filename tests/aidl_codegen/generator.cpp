#include "tests/aidl_codegen/target.hpp"
#include "tools/aidl_codegen/driver.hpp"

int main(int argc, char** argv) noexcept {
    return tools::aidl::codegen::run<tests::aidl::codegen::FixtureTarget>(argc, argv);
}
