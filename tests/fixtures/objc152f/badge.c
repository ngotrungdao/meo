#include "badge_internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static DWORD owner;
static int on_owner(void) { return owner == GetCurrentThreadId(); }
#else
#include <pthread.h>
static pthread_t owner;
static int started;
static int on_owner(void) { return started && pthread_equal(owner, pthread_self()); }
#endif

static _Thread_local int status;
static Badge *registered;
static int fault, last_ticket;
int badge_counts[BADGE_ACTIVE + 1];

int badge_start(void) {
#ifdef __APPLE__
    if (!pthread_main_np())
        return BADGE_THREAD;
#endif
#ifdef _WIN32
    if (!owner)
        owner = GetCurrentThreadId();
#else
    if (!started) {
        owner = pthread_self();
        started = 1;
    }
#endif
    return on_owner() ? 0 : BADGE_THREAD;
}

int badge_status(void) { return status; }
#ifdef BADGE_TESTING
int badge_count(int index) {
    if (!on_owner())
        return BADGE_THREAD;
    return index < 0 || index > BADGE_ACTIVE ? BADGE_INVALID : badge_counts[index];
}
int badge_fail_next(int stage) {
    if (!on_owner())
        return BADGE_THREAD;
    if (stage < 0 || stage > 4)
        return BADGE_INVALID;
    fault = stage;
    return 0;
}
#endif

static int check(const Badge *b) {
    if (!on_owner())
        return BADGE_THREAD;
    return !b ? BADGE_INVALID : b->ticket ? 0 : BADGE_CANCELLED;
}

static void detach(Badge *b) {
    if (!b->ticket)
        return;
    Badge **link = &registered;
    while (*link != b)
        link = &(*link)->next;
    *link = b->next;
    b->next = NULL;
    b->ticket = 0;
    payload_detach(b);
    ++badge_counts[BADGE_DETACH];
}

static void destroy(Badge *b) {
    detach(b);
    b->bytes = NULL;
    if (b->payload)
        payload_release(b);
    free(b);
    ++badge_counts[BADGE_FREE];
}

static void *make(const void *label, size_t length, int value) {
    int fail = fault;
    fault = 0;
    if (last_ticket == INT_MAX || badge_counts[BADGE_ALLOC] == INT_MAX) {
        status = BADGE_LIMIT;
        return NULL;
    }
    Badge *b = fail == 1 ? NULL : calloc(1, sizeof(*b));
    if (!b) {
        status = BADGE_MEMORY;
        return NULL;
    }
    ++badge_counts[BADGE_ALLOC];
    b->length = length;
    b->value = value;
    status = payload_init(b, label, fail);
    if (!status) {
        b->ticket = ++last_ticket;
        b->next = registered;
        registered = b;
        ++badge_counts[BADGE_ATTACH];
        status = payload_subscribe(b, fail);
    }
    if (status) {
        destroy(b);
        return NULL;
    }
    return b;
}

void *badge_create(const char *label) {
    if (!on_owner() || !label) {
        status = on_owner() ? BADGE_INVALID : BADGE_THREAD;
        return NULL;
    }
    return make(label, strlen(label), 0);
}

void *badge_copy(void *source) {
    Badge *b = source;
    status = check(b);
    if (status)
        return NULL;
    return make(b->bytes, b->length, b->value);
}

int badge_query(void *handle) {
    Badge *b = handle;
    int result = check(b);
    return result ? result : b->value;
}
int badge_byte(void *handle, int index) {
    Badge *b = handle;
    int result = check(b);
    if (result)
        return result;
    return index < 0 || (size_t)index >= b->length ? BADGE_INVALID : b->bytes[index];
}
int badge_ticket(void *handle) {
    Badge *b = handle;
    int result = check(b);
    return result ? result : b->ticket;
}
int badge_notify(int ticket, int value) {
    if (!on_owner())
        return BADGE_THREAD;
    if (value < 0)
        return BADGE_INVALID;
    for (Badge *b = registered; b; b = b->next) {
        if (b->ticket != ticket)
            continue;
        if (badge_counts[BADGE_DELIVERED] == INT_MAX)
            return BADGE_LIMIT;
        ++badge_counts[BADGE_ACTIVE];
        int result = payload_deliver(b, value);
        --badge_counts[BADGE_ACTIVE];
        if (!result)
            ++badge_counts[BADGE_DELIVERED];
        return result;
    }
    return BADGE_STALE;
}
int badge_cancel(void *handle) {
    int result = check(handle);
    if (!result)
        detach(handle);
    return result;
}
void badge_close(void *handle) {
    status = on_owner() ? 0 : BADGE_THREAD;
    if (handle && !status)
        destroy(handle);
}
