#include "scratch.h"
#include <stdio.h>

int main(void) {
    meo_context *context = NULL;
    if (meo_p7_scratch_context_create(&context) != MEO_OK) return 1;
    int failed = 0;
    for (int i = 0; i < 256; ++i) {
        int64_t result = -1;
        if (meo_p7_scratch_roundtrip(context, 256, &result) != MEO_EXCEPTION ||
            result != -1 ||
            meo_p7_scratch_roundtrip(context, i, &result) != MEO_OK ||
            result != i) {
            failed = 1;
            break;
        }
    }
    if (meo_p7_scratch_context_destroy(context) != MEO_OK || failed) return 1;
    puts("256 bytes verified, 256 exceptions recovered");
    return 0;
}
