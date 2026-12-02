#pragma once

// Compiler ABI boundary only. Apply to address-independent value types; Clang
// may omit copy-constructor side effects when passing an annotated value.
// Resource owners inside a union facade must also carry this annotation for
// that facade to use the same direct register calling convention.
// https://clang.llvm.org/docs/AttributeReference.html#trivial-abi
#if defined(__clang__)
#if __has_attribute(trivial_abi)
#define JAVALESS_TRIVIAL_ABI [[clang::trivial_abi]]
#else
#define JAVALESS_TRIVIAL_ABI
#endif
#else
#define JAVALESS_TRIVIAL_ABI
#endif

// Small header-defined forwarding/adaptation operations. This is an optimizer
// request, not a substitute for a visible body or an ABI/layout guarantee.
#if defined(__clang__) || defined(__GNUC__)
#define JAVALESS_FORCE_INLINE inline __attribute__((__always_inline__))
#elif defined(_MSC_VER)
#define JAVALESS_FORCE_INLINE __forceinline
#else
#define JAVALESS_FORCE_INLINE inline
#endif
