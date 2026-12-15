#include "calculator.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    vo4_context *context = NULL;
    int64_t value = 0;
    if (vo4_p10_calculator_context_create(&context) != VO4_OK)
        return 1;
    vo4_status status = vo4_p10_calculator_add(context, 19, 23, &value);
    vo4_buffer greeting = {0}, bytes = {0};
    const unsigned char input[] = {0, 255};
    if (status == VO4_OK)
        status = vo4_p10_calculator_greet(context, (const unsigned char *)"Vo4", 3, &greeting);
    if (status == VO4_OK && (greeting.length != 11 || memcmp(greeting.data, "Hello, Vo4!", 11)))
        status = VO4_FAILED;
    if (status == VO4_OK)
        status = vo4_p10_calculator_invert_bytes(context, input, sizeof(input), &bytes);
    if (status == VO4_OK && (bytes.length != 2 || bytes.data[0] != 255 || bytes.data[1] != 0))
        status = VO4_FAILED;
    if (status == VO4_OK) {
        char message[1024];
        size_t required = 0;
        if (vo4_p10_calculator_fail(context) != VO4_EXCEPTION ||
            vo4_p10_calculator_last_error_message(context, message, sizeof(message), &required) != VO4_OK ||
            !strstr(message, "CalculatorError"))
            status = VO4_FAILED;
    }
    if (vo4_p10_calculator_buffer_release(&greeting) != VO4_OK)
        status = VO4_FAILED;
    if (vo4_p10_calculator_buffer_release(&bytes) != VO4_OK)
        status = VO4_FAILED;
    if (status == VO4_OK)
        printf("%" PRId64 "\n", value);
    else if (status == VO4_EXCEPTION) {
        vo4_error error = {0};
        if (vo4_p10_calculator_last_error(context, &error) == VO4_OK && error.name)
            fprintf(stderr, "%s at %s:%" PRId32 "\n", error.name, error.path, error.line);
    }
    if (vo4_p10_calculator_context_destroy(context) != VO4_OK)
        return 1;
    return status == VO4_OK ? 0 : 1;
}
