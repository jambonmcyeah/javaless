#include "tests/aidl_codegen/exercise_bindings.h"
#include "tests/aidl_codegen/arrays_bindings.h"
#include "tests/aidl_codegen/service16_bindings.h"
#include "tests/aidl_codegen/service17_bindings.h"

/* This deliberately compiles as C17; the generated ABI must not accidentally
 * inherit C++ containers, references, overloads or exception specifications. */
int main(void) {
    javaless_codec_v1_nexercise_njl_2efixture_2eIExercise_ncompare_request request = {0};
    request.f_nleft = 4;
    request.f_nright = 7;
    return request.f_nleft + request.f_nright == 11 ? 0 : 1;
}
