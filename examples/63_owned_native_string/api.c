#include "api.h"
#include <stdlib.h>
#include <string.h>

static int64_t active;

void *native_message(void) {
    static const char message[] = "caf\303\251";
    char *result = malloc(sizeof(message));
    if (!result)
        return NULL;
    memcpy(result, message, sizeof(message));
    ++active;
    return result;
}

void native_release(void *pointer) {
    if (pointer) {
        --active;
        free(pointer);
    }
}

size_t native_capacity(void *pointer) {
    return pointer ? 6 : 0;
}

int64_t native_active(void) {
    return active;
}
