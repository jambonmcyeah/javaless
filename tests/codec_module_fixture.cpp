#include <sdk/os/codec_abi.h>

// This deliberately small host DSO uses the same versioned C boundary as
// generated modules. Its only import is supplied by codec_module_test.
extern "C" {

extern const codec_identity codec_v1_identity = {
    CODEC_ABI_VERSION, sizeof(codec_identity),
    {'a','a','a','a','a','a','a','a','a','a','a','a','a','a','a','a',
     'a','a','a','a','a','a','a','a','a','a','a','a','a','a','a','a',
     'a','a','a','a','a','a','a','a','a','a','a','a','a','a','a','a',
     'a','a','a','a','a','a','a','a','a','a','a','a','a','a','a','a'}
};

codec_status codec_v1_fixture_first(codec_call* call, int32_t* value) noexcept {
    return codec_v1_read_i32(call, value);
}

codec_status codec_v1_fixture_second(codec_call*, int32_t* value) noexcept {
    constexpr int32_t second_value = 91;
    *value = second_value;
    return CODEC_OK;
}

#if defined(TEST_CODEC_CONSTRUCTOR)
__attribute__((constructor)) static void initialize_codec() noexcept {
    int32_t value = 0;
    (void)codec_v1_read_i32(nullptr, &value);
}
#endif

} // extern "C"
