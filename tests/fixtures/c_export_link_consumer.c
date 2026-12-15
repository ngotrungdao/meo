#include "generated.h"
#include <stdint.h>

int main(void) {
    vo4_context *context = 0;
    int64_t value = 0;
    uint8_t flag = 0;
    if (vo4_context_create(&context) != VO4_OK ||
        vo4_add(context, 19, 23, &value) != VO4_OK || value != 42 ||
        vo4_invert(context, 0, &flag) != VO4_OK || flag != 1 ||
        vo4_clear(context) != VO4_OK ||
        vo4_context_destroy(context) != VO4_OK)
        return 1;
    return 0;
}
