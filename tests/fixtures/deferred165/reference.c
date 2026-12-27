/* Provider-level state, accounting and boundary checks for both bridges. */
#include <stdio.h>
#include <string.h>
#include <provider.c>
static size_t copied;
static void *copy_bytes(void *dst, const void *src, size_t n) {
    copied += n;
    return memcpy(dst, src, n);
}
#define memcpy copy_bytes
#include "manual.c"
#include "bindings.c"
#undef memcpy

typedef int64_t (*Worker)(uint8_t *, int64_t, const struct Port *, void *);
struct Probe { int (*alive)(void *); int calls, stop; };
static int poll_active(void *context) {
    struct Probe *probe = context;
    return ++probe->calls != probe->stop;
}

static size_t trace(Worker work, int mode, int stop, int64_t expected) {
    struct Port *p = openPort(mode);
    struct Probe probe = {poll_active, 0, stop};
    uint8_t data[] = {40, 7, 8, 9};
    copied = 0;
    if (!p || work(data, 4, p, &probe) != expected || data[0] != (expected == 1 ? 42 : 40) ||
        data[1] != 7 || data[2] != 8 || data[3] != 9 || pending || p->slot->busy) abort();
    if (mode == 3) {
        /* A duplicate from the previous operation arrives on this same handle. */
        data[0] = 40;
        if (work(data, 4, p, &probe) != 1 || data[0] != 42 || p->slot->step != 2) abort();
    }
    closePort(p);
    return copied;
}

static void check(int mode, int stop, int64_t expected) {
    int before[] = {starts, cancels, drains, acknowledgements, retires, deferred};
    size_t n = trace(manualWork, mode, stop, expected);
    int mid[] = {starts, cancels, drains, acknowledgements, retires, deferred};
    if (trace(meo_worker_work, mode, stop, expected) != n) abort();
    int after[] = {starts, cancels, drains, acknowledgements, retires, deferred};
    for (int i = 0; i < 6; i++) if (after[i] - mid[i] != mid[i] - before[i]) abort();
    if (!mode && !stop && n != 5) abort();
}

/* The direct synchronous counterpart never retains or copies the caller's range. */
static int64_t synchronous(uint8_t *bytes, size_t n) {
    if (!n) return 0;
    bytes[0] += 2;
    return 1;
}

int main(void) {
    uint8_t baseline[4] = {40, 7, 8, 9};
    if (synchronous(baseline, 4) != 1 || baseline[0] != 42 || baseline[3] != 9 || copied) abort();
    refuse_open = 1;
    if (openPort(0)) abort();
    refuse_open = 0;
    check(0, 0, 1);
    for (int i = 1; i <= 10; i++) check(i, i == 5 || i == 6 ? 4 : 0, i == 3 ? 1 : -6);
    for (int i = 1; i <= 4; i++) check(0, i, -6);
    struct Port *p = openPort(0);
    struct Probe probe = {poll_active, 0, 0};
    uint8_t data[17] = {40};
    if (meo_worker_work(NULL, 0, p, &probe) ||
        meo_worker_work(data, 17, p, &probe) != -6 ||
        meo_worker_work(data, -1, p, &probe) != -6 ||
        meo_worker_work(NULL, 4, p, &probe) != -6 ||
        meo_worker_work(p->slot->bytes, 4, p, &probe) != -6 ||
        meo_worker_nativeOnly(data, 1, p, &probe) != -6) abort();
    copied = 0;
    if (meo_worker_nativeOnly(NULL, 0, p, &probe) || copied || samplePort(p) != baseline[0]) abort();
    if (meo_worker_sendBytes(data, 4, p, &probe) || copied != 4 || samplePort(p) != 40) abort();
    if (meo_worker_receiveBytes(data, 4, p, &probe) != 1 || copied != 5 || data[0] != 42) abort();
    closePort(p);
    if (pending || opened != closed || peak != 1 || drains != acknowledgements ||
        drains != starts || deferred != 4) abort();
    printf("starts %d drains %d cancels %d retires %d deferred %d peak %d pending %d "
           "owners %d releases %d copied %zu peak_payload %zu\n", (int)starts, (int)drains, (int)cancels,
           (int)retires, (int)deferred, (int)peak, (int)pending, (int)opened, (int)closed, copied, sizeof(((struct Slot *)0)->bytes) - 1);
}
