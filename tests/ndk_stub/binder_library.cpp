// Host-only fake libbinder_ndk.so for actual ELF symbol-resolution tests.
// Never package or load this file on Android. See binder_parcel.h for limits.
#define EXECAPP_BUILD_TEST_BINDER_LIBRARY
#include <android/binder_parcel.h>
