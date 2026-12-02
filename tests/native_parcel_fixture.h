#pragma once

#include "common/native_parcel.h"

#include <array>
#include <initializer_list>
#include <utility>

// Small hand-encoded test functions exercise the native ABI without linking
// LLVM into the transport tests. They are not a production compiler, framework
// schema, or device evidence. Each function performs exactly three API reads.
inline execapp::NativeParcelProgram TestNativeReader(bool configuration) {
    using namespace execapp;
    NativeParcelProgram program;
    program.name = configuration ? "Configuration" : "ApplicationInfo";
    program.register_count = 2;
    program.capture_count = configuration ? 1 : 0;
    program.fields = configuration
        ? std::vector<std::string>{"Configuration.syntheticNumber", "WindowConfiguration.mBounds", "Configuration.syntheticEnabled"}
        : std::vector<std::string>{"ApplicationInfo.syntheticNumber", "ApplicationInfo.syntheticName", "ApplicationInfo.syntheticEnabled"};
    struct Read { NativeParcelRead kind; uint32_t destination; uint32_t flags; };
    const std::array<Read, 3> reads{{
        {NativeParcelRead::I32, 0, 0},
        {configuration ? NativeParcelRead::Rect : NativeParcelRead::String8, 1,
         configuration ? kNativeCaptureRect : 0},
        {NativeParcelRead::Boolean, 0, 0},
    }};
    auto& code = program.code;
    const auto word = [&](uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) code.push_back(static_cast<uint8_t>(value >> (i * 8)));
    };
    std::vector<size_t> error_branches;
    if (program.architecture == NativeParcelArchitecture::X86_64) {
        const auto bytes = [&](std::initializer_list<uint8_t> value) { code.insert(code.end(), value); };
        // Preserve frame/API in r12/r13 and keep the System V call stack aligned.
        bytes({0xf3, 0x0f, 0x1e, 0xfa, 0x41, 0x54, 0x41, 0x55, 0x48, 0x83, 0xec, 0x08,
               0x49, 0x89, 0xfc, 0x49, 0x89, 0xf5});
        for (size_t i = 0; i < reads.size(); ++i) {
            bytes({0x41, 0xc7, 0x44, 0x24, 0x1c}); word(static_cast<uint32_t>(i));
            bytes({0x41, 0x83, 0x44, 0x24, 0x14, 0x01});
            bytes({0x4c, 0x89, 0xe7, 0xbe}); word(reads[i].destination);
            bytes({0xba}); word(reads[i].flags);
            bytes({0x41, 0xff, 0x95}); word(8 + 8 * static_cast<uint32_t>(reads[i].kind));
            bytes({0x85, 0xc0, 0x0f, 0x85});
            error_branches.push_back(code.size()); word(0);
        }
        const size_t epilogue = code.size();
        bytes({0x48, 0x83, 0xc4, 0x08, 0x41, 0x5d, 0x41, 0x5c, 0xc3});
        for (size_t patch : error_branches) {
            const auto distance = static_cast<uint32_t>(epilogue - (patch + 4));
            for (unsigned i = 0; i < 4; ++i) code[patch + i] = distance >> (i * 8);
        }
    } else {
        // AAPCS64: save x19/x20 and LR, preserve 16-byte stack alignment; x18
        // remains untouched. BTI C is a compatible hint on older ARMv8 CPUs.
        for (uint32_t instruction : {0xd503245fU, 0xa9be7bfdU, 0xa90153f3U,
                                     0x910003fdU, 0xaa0003f3U, 0xaa0103f4U}) word(instruction);
        for (size_t i = 0; i < reads.size(); ++i) {
            word(0x52800009U | (static_cast<uint32_t>(i) << 5));
            word(0xb9000000U | (7U << 10) | (19U << 5) | 9U);
            word(0xb9400000U | (5U << 10) | (19U << 5) | 9U);
            word(0x11000529U);
            word(0xb9000000U | (5U << 10) | (19U << 5) | 9U);
            word(0xaa1303e0U);
            word(0x52800001U | (reads[i].destination << 5));
            word(0x52800002U | (reads[i].flags << 5));
            word(0xf9400000U | ((1 + static_cast<uint32_t>(reads[i].kind)) << 10) | (20U << 5) | 16U);
            word(0xd63f0200U);
            error_branches.push_back(code.size()); word(0);
        }
        const size_t epilogue = code.size();
        for (uint32_t instruction : {0xa94153f3U, 0xa8c27bfdU, 0xd65f03c0U}) word(instruction);
        for (size_t patch : error_branches) {
            const uint32_t instruction = 0x35000000U | (static_cast<uint32_t>((epilogue - patch) / 4) << 5);
            for (unsigned i = 0; i < 4; ++i) code[patch + i] = instruction >> (i * 8);
        }
    }
    return program;
}

inline execapp::NativeParcelLayouts TestNativeParcelLayouts() {
    return {TestNativeReader(false), TestNativeReader(true)};
}

inline execapp::NativeParcelProgram TestNativeReturn(int32_t result = 37) {
    auto program = TestNativeReader(false);
    program.fields = {"test.return"};
    program.code.clear();
    const uint32_t bits = static_cast<uint32_t>(result);
    if (program.architecture == execapp::NativeParcelArchitecture::X86_64) {
        program.code = {0xf3, 0x0f, 0x1e, 0xfa, 0xb8};
        for (unsigned i = 0; i < 4; ++i) program.code.push_back(bits >> (i * 8));
        program.code.push_back(0xc3);
    } else {
        for (uint32_t instruction : {0xd503245fU, 0x52800000U | ((bits & 0xffffU) << 5),
                                     0x72a00000U | ((bits >> 16) << 5), 0xd65f03c0U})
            for (unsigned i = 0; i < 4; ++i) program.code.push_back(instruction >> (i * 8));
    }
    return program;
}
