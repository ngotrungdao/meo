#include "calculator.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    meo_context *context = NULL;
    int64_t value = 0;
    if (meo_p10_calculator_context_create(&context) != MEO_OK)
        return 1;
    meo_status status = meo_p10_calculator_add(context, 19, 23, &value);
    meo_buffer greeting = {0}, bytes = {0};
    const unsigned char input[] = {0, 255};
    if (status == MEO_OK)
        status = meo_p10_calculator_greet(context, (const unsigned char *)"Meo", 3, &greeting);
    if (status == MEO_OK && (greeting.length != 11 || memcmp(greeting.data, "Hello, Meo!", 11)))
        status = MEO_FAILED;
    if (status == MEO_OK)
        status = meo_p10_calculator_invert_bytes(context, input, sizeof(input), &bytes);
    if (status == MEO_OK && (bytes.length != 2 || bytes.data[0] != 255 || bytes.data[1] != 0))
        status = MEO_FAILED;
    if (status == MEO_OK) {
        char message[1024];
        size_t required = 0;
        if (meo_p10_calculator_fail(context) != MEO_EXCEPTION ||
            meo_p10_calculator_last_error_message(context, message, sizeof(message), &required) != MEO_OK ||
            !strstr(message, "CalculatorError"))
            status = MEO_FAILED;
    }
    if (meo_p10_calculator_buffer_release(&greeting) != MEO_OK)
        status = MEO_FAILED;
    if (meo_p10_calculator_buffer_release(&bytes) != MEO_OK)
        status = MEO_FAILED;
    if (status == MEO_OK)
        printf("%" PRId64 "\n", value);
    else if (status == MEO_EXCEPTION) {
        meo_error error = {0};
        if (meo_p10_calculator_last_error(context, &error) == MEO_OK && error.name)
            fprintf(stderr, "%s at %s:%" PRId32 "\n", error.name, error.path, error.line);
    }
    if (meo_p10_calculator_context_destroy(context) != MEO_OK)
        return 1;
    return status == MEO_OK ? 0 : 1;
}
