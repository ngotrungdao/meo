#ifndef VO4_TEST_HEADER
#define VO4_TEST_HEADER "generated.h"
#endif
#include VO4_TEST_HEADER
#include <stdint.h>

int main(void) {
    vo4_context *context = 0;
    int64_t value = 0;
    uint8_t flag = 0;
    if (vo4_p7_exports_context_create(&context) != VO4_OK ||
        vo4_p7_exports_add(context, 19, 23, &value) != VO4_OK || value != 42 ||
        vo4_p7_exports_invert(context, 0, &flag) != VO4_OK || flag != 1 ||
        vo4_p7_exports_clear(context) != VO4_OK ||
        vo4_p7_exports_context_destroy(context) != VO4_OK)
        return 1;
    return 0;
}
