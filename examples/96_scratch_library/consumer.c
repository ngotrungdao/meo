#include "scratch.h"
#include <stdio.h>

int main(void) {
    vo4_context *context = NULL;
    if (vo4_p7_scratch_context_create(&context) != VO4_OK) return 1;
    int failed = 0;
    for (int i = 0; i < 256; ++i) {
        int64_t result = -1;
        if (vo4_p7_scratch_roundtrip(context, 256, &result) != VO4_EXCEPTION ||
            result != -1 ||
            vo4_p7_scratch_roundtrip(context, i, &result) != VO4_OK ||
            result != i) {
            failed = 1;
            break;
        }
    }
    if (vo4_p7_scratch_context_destroy(context) != VO4_OK || failed) return 1;
    puts("256 bytes verified, 256 exceptions recovered");
    return 0;
}
