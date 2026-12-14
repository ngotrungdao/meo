#include "api.h"
#include <stdlib.h>
#include <string.h>

static int active;

size_t sample_length(const char *text) {
    return strlen(text);
}

void sample_fill(void *data, size_t length) {
    unsigned char *bytes = data;
    for (size_t i = 0; i < length; i++)
        bytes[i] = 2;
}

size_t sample_sum(const void *data, size_t length) {
    const unsigned char *bytes = data;
    size_t sum = 0;
    for (size_t i = 0; i < length; i++)
        sum += bytes[i];
    return sum;
}

void *sample_no_handle(void) {
    return NULL;
}

void *sample_borrowed(void) {
    static int value = 9;
    return &value;
}

int sample_inspect(void *pointer) {
    return *(int *)pointer;
}

void *sample_open(int value) {
    int *handle = malloc(sizeof(*handle));
    if (!handle)
        return NULL;
    *handle = value;
    active++;
    return handle;
}

void sample_close(void *handle) {
    free(handle);
    active--;
}

int sample_read(void *handle) {
    return *(int *)handle;
}

int sample_active(void) {
    return active;
}
