#include "api.h"
#include <string.h>

size_t text_copy(const char *text, void *data, size_t capacity) {
    size_t length = strlen(text);
    size_t count = length < capacity ? length : capacity;
    memcpy(data, text, count);
    return count;
}

size_t bytes_sum(const void *data, size_t length) {
    const unsigned char *bytes = data;
    size_t sum = 0;
    for (size_t i = 0; i < length; i++)
        sum += bytes[i];
    return sum;
}
