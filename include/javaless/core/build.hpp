#pragma once

#if !defined(__cplusplus) || __cplusplus <= 202002L
#error "javaless requires C++23; compile with -std=c++23"
#endif

#include <version>

#if !defined(__cpp_lib_expected) || __cpp_lib_expected < 202202L
#error "javaless requires a C++23 standard library with std::expected"
#endif
