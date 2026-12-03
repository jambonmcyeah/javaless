#pragma once

#if !defined(__clang__)
#error "javaless requires Clang; its value ABI and inline contracts use Clang attributes directly"
#endif

// Clang 21 reports the C++26 draft dialect as 202400L. Keep the feature checks
// below independent: selecting a language mode does not provide library APIs.
#if !defined(__cplusplus) || __cplusplus < 202400L
#error "javaless requires C++26; compile with -std=c++2c"
#endif

#include <version>

#if !defined(__cpp_lib_expected) || __cpp_lib_expected < 202202L
#error "javaless requires standard-library support for std::expected"
#endif
