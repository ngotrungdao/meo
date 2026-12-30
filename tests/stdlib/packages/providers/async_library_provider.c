#define _POSIX_C_SOURCE 200809L
#include "../../../language/modules/projects/async_library/main.h"
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

int64_t tiny_stream(uint8_t *data, int64_t length, void *sink) {
    typedef int (*Append)(void *, const void *, size_t);
    Append append = *(Append *)sink;
    if (length != 1) return -7;
    int fail = data[0];
    data[0] = 77;
    for (uint8_t i = 1; i <= 65; ++i)
        if (!append(sink, &i, 1)) return -8;
    return fail ? -6 : 0;
}

int64_t increment(uint8_t *data, int64_t length) {
    ++data[0];
    return length;
}

/* The fixture creates and releases handles on one isolate. Check the
   final balance after delayed cancellation and on allocation failures. */
static unsigned acquired, released;
static void check_steps(void) {
    if (acquired != released) abort();
}

uint8_t *make_step(void) {
    if (!acquired && atexit(check_steps)) abort();
    uint8_t *step = malloc(1);
    if (step) {
        *step = 2;
        ++acquired;
    }
    return step;
}

void drop_step(uint8_t *step) {
    if (!step || *step != 2 || ++released > acquired) abort();
    free(step);
}

int64_t add_step(uint8_t *data, int64_t length, const uint8_t *step) {
    if (*data == 99) {
#ifdef _WIN32
        Sleep(30);
#else
        struct timespec delay = {0, 30000000};
        nanosleep(&delay, NULL);
#endif
    }
    *data += *step;
    return length;
}

int64_t empty_step(uint8_t *data, int64_t length) {
    return length == 0 ? 0 : -6;
}

int64_t pair_step(uint8_t *data, int64_t length, const uint8_t *a, const uint8_t *b,
                  uint8_t *errors, int64_t size, void *context) {
    typedef int (*Poll)(void *);
    Poll active = *(Poll *)context;
    if (!active(context)) return -7;
    if (size != 4 || length != 1 || errors[0] || errors[3]) abort();
    if (*data == 99) {
        add_step(data, length, a);
        if (!active(context)) return -7;
    }
    errors[0] = 73;
    errors[3] = *a + *b;
    if (*data == 38) {
        *data += *a + *b;
        return 1;
    }
    *data = 0;
    return -7;
}

int64_t reject_data(uint8_t *data, int64_t length) {
    *data = 0;
    return -6;
}

int64_t prefix(uint8_t *data, int64_t length) {
    if (length != 2) return -6;
    data[0] = 42;
    data[1] = 0;
    return 1;
}

int64_t oversized(uint8_t *data, int64_t length) {
    *data = 0;
    return length + 1;
}
