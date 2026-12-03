#include "backend/android17/os/codec_abi.h"

// This deliberately small host DSO uses the same versioned C boundary as
// generated modules. Its only import is supplied by codec_module_test.
extern "C" {

extern const javaless_codec_identity javaless_codec_v1_identity = {
    JAVALESS_CODEC_ABI_VERSION, sizeof(javaless_codec_identity),
    {'a','a','a','a','a','a','a','a','a','a','a','a','a','a','a','a',
     'a','a','a','a','a','a','a','a','a','a','a','a','a','a','a','a',
     'a','a','a','a','a','a','a','a','a','a','a','a','a','a','a','a',
     'a','a','a','a','a','a','a','a','a','a','a','a','a','a','a','a'}
};

javaless_codec_status javaless_codec_v1_fixture_first(javaless_codec_call* call, int32_t* value) noexcept {
    return javaless_codec_v1_read_i32(call, value);
}

javaless_codec_status javaless_codec_v1_fixture_second(javaless_codec_call*, int32_t* value) noexcept {
    constexpr int32_t second_value = 91;
    *value = second_value;
    return JAVALESS_CODEC_OK;
}

#if defined(JAVALESS_TEST_CODEC_CONSTRUCTOR)
__attribute__((constructor)) static void initialize_codec() noexcept {
    int32_t value = 0;
    (void)javaless_codec_v1_read_i32(nullptr, &value);
}
#endif

} // extern "C"
