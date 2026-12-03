#pragma once

#include "backend/android17/os/parcel/native_parcel.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#if !defined(EXECAPP_NATIVE_FIXTURE_DIR)
#error "Build the host ELF fixtures and define EXECAPP_NATIVE_FIXTURE_DIR"
#endif

inline void LoadNativeFixture(backend::android17::os::detail::NativeParcelProgram& program, std::string_view fixture) {
    program.module_name = "libjavaless_fixture_" + std::string(fixture) + ".so";
    const auto path = std::filesystem::path(EXECAPP_NATIVE_FIXTURE_DIR) / program.module_name;
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("Missing host ELF fixture: " + path.string());
    program.code.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    std::string error;
    if (!backend::android17::os::detail::SealNativeParcelProgram(&program, &error)) throw std::runtime_error(error);
}

inline backend::android17::os::detail::NativeParcelProgram TestNativeReader(bool configuration) {
    backend::android17::os::detail::NativeParcelProgram program;
    program.name = configuration ? "Configuration" : "ApplicationInfo";
    program.register_count = 2;
    program.capture_count = configuration ? 1 : 0;
    program.fields = configuration
        ? std::vector<std::string>{"Configuration.syntheticNumber", "WindowConfiguration.mBounds", "Configuration.syntheticEnabled"}
        : std::vector<std::string>{"ApplicationInfo.syntheticNumber", "ApplicationInfo.syntheticName", "ApplicationInfo.syntheticEnabled"};
    LoadNativeFixture(program, configuration ? "configuration" : "application");
    return program;
}

inline backend::android17::os::detail::NativeParcelLayouts TestNativeParcelLayouts() {
    return {TestNativeReader(false), TestNativeReader(true)};
}

inline backend::android17::os::detail::NativeParcelProgram TestNativeReturn(std::int32_t result = 37) {
    if (result != 37 && result != 51 && result != 77)
        throw std::invalid_argument("Unsupported host ELF return fixture");
    backend::android17::os::detail::NativeParcelProgram program;
    program.name = "ApplicationInfo";
    program.register_count = 2;
    program.fields = {"test.return"};
    LoadNativeFixture(program, "return" + std::to_string(result));
    return program;
}
