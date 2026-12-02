#pragma once

// This is the only generic header that selects a concrete implementation.
// The injected provider includes backend contracts/components, never frontend
// headers. Every translation unit in one artifact uses the same selection.
#if (defined(JAVALESS_BACKEND_ANDROID17) + defined(JAVALESS_BACKEND_JNI) + \
     defined(JAVALESS_BACKEND_TEST)) != 1
#error "Select exactly one JAVALESS_BACKEND_ANDROID17, JAVALESS_BACKEND_JNI or JAVALESS_BACKEND_TEST"
#elif !defined(JAVALESS_BACKEND_HEADER) || !defined(JAVALESS_BACKEND_TYPE)
#error "The selected backend requires JAVALESS_BACKEND_HEADER and JAVALESS_BACKEND_TYPE"
#else

#include JAVALESS_BACKEND_HEADER

namespace javaless {

using Backend = JAVALESS_BACKEND_TYPE;
static_assert(backend::ContextBackend<Backend>,
              "The selected backend does not satisfy the context contract");
#if defined(JAVALESS_BACKEND_ANDROID17)
static_assert(Backend::kind == backend::Kind::android17,
              "Android 17 selection has the wrong backend type");
#elif defined(JAVALESS_BACKEND_JNI)
static_assert(Backend::kind == backend::Kind::jni,
              "JNI selection has the wrong backend type");
#else
static_assert(Backend::kind == backend::Kind::test,
              "Host test selection has the wrong backend type");
#endif

} // namespace javaless

#endif
