#include "calculator.h"
#include <inttypes.h>
#include <stdio.h>

int main(void) {
    vo4_context *context = NULL;
    int64_t value = 0;
    if (vo4_p10_calculator_context_create(&context) != VO4_OK)
        return 1;
    vo4_status status = vo4_p10_calculator_add(context, 19, 23, &value);
    if (status == VO4_OK)
        printf("%" PRId64 "\n", value);
    if (vo4_p10_calculator_context_destroy(context) != VO4_OK)
        return 1;
    return status == VO4_OK ? 0 : 1;
}
