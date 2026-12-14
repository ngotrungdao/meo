#include "api.h"
#include <stdlib.h>

static int active;
static int closed;

void *handle_open(int value) {
    if (!value)
        return NULL;
    int *handle = malloc(sizeof(*handle));
    if (!handle)
        return NULL;
    *handle = value;
    active++;
    return handle;
}

void handle_close(void *handle) {
    free(handle);
    active--;
    closed++;
}

int handle_value(void *handle) {
    return *(int *)handle;
}

int handle_active(void) {
    return active;
}

int handle_closed(void) {
    return closed;
}
