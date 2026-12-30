/* Instrument the real consumer, adapter and runtime together. Only this
   synchronous test provider touches these counters. */
#define MEO_ALLOCATION_PROBE_ENTRY run_checked
#include "../../../memory/allocations/providers/allocation_probe.c"
#include <time.h>

static unsigned allocations, frees, admitted, merged, delivered, discarded, rejected, copied;
static uint64_t first_post, first_ns;

static uint64_t nanos(void) {
#ifdef _WIN32
    LARGE_INTEGER counter, frequency;
    QueryPerformanceCounter(&counter);
    QueryPerformanceFrequency(&frequency);
    uint64_t ticks = counter.QuadPart, hz = frequency.QuadPart;
    return ticks / hz * 1000000000u + (ticks % hz) * 1000000000u / hz;
#else
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) abort();
    return (uint64_t)t.tv_sec * 1000000000u + t.tv_nsec;
#endif
}

static void *channel_alloc(size_t n, size_t bytes) {
    if (n != 1 || bytes != 1024) abort();
    void *p = calloc(n, bytes);
    if (p) ++allocations;
    return p;
}
static void channel_free(void *p) { ++frees; free(p); }
static void *payload_copy(void *to, const void *from, size_t n) {
    copied += (unsigned)n;
    return memcpy(to, from, n);
}
#define calloc channel_alloc
#define free channel_free
#define memcpy payload_copy
#include "bindings.c"
#undef memcpy
#undef free
#undef calloc

#define command send_notice
#define current_object validate_notice
#define detach_events detach_source
#include <provider.c>
#undef command
#undef current_object
#undef detach_events

int command(int n) {
    if (n == -1 || n == -2) return send_notice(n);
    meo_events_listen_events_channel *ch = source.context;
    int before = atomic_load(&ch->count);
    unsigned bytes = copied;
    if (n == 1) first_post = nanos();
    int result = send_notice(n);
    if (atomic_load(&ch->count) == before + 1) ++admitted;
    else if (copied != bytes) ++merged;
    else ++rejected;
    return result;
}

int current_object(struct Stream *s, int slot, int generation) {
    if (!delivered) first_ns = nanos() - first_post;
    int valid = validate_notice(s, slot, generation);
    if (valid) ++delivered;
    else ++discarded;
    return valid;
}

void detach_events(struct Stream *s, void (*done)(void *), void *data) {
    meo_events_listen_events_channel *ch = data;
    discarded += atomic_load(&ch->count);
    detach_source(s, done, data);
}

static void check_events(void) {
    if (allocations != frees || balance() < 0 || atomic_load(&meo_events_listen_events_reserved)
        || meo_callback_live || meo_io_requests || meo_io_buffer_bytes || meo_io_heap.bytes
        || admitted != delivered + discarded) abort();
    fprintf(stderr, "channels %u frees %u pending 0\n", allocations, frees);
}

int main(int argc, char **argv) {
    if (atexit(check_events)) return 91;
    int status = run_checked(argc, argv);
    if (!status) {
        if (admitted != 14 || delivered != 12 || discarded != 2 || merged != 2 ||
            rejected != 5 || copied != 64 || allocations != 2) abort();
        fprintf(stderr, "accepted %u delivered %u merged %u discarded %u rejected %u bytes %u ns %llu\n",
                admitted + merged, delivered, merged, discarded, rejected, copied, (unsigned long long)first_ns);
    }
    return status;
}
