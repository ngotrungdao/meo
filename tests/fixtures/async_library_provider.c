#define _POSIX_C_SOURCE 200809L
#include "modules/async_library/main.h"
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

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
