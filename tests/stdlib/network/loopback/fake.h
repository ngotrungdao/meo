/* Scripted transport for the installed Meo Session, without live sockets.
   A cancellation is acknowledged only after the worker touches its lease
   one last time. Early release fails either the counter check or ASan. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
typedef struct { int action, pause, running, partial; } FakeSession;
typedef struct { FakeSession *state; FakeSession storage; } FakeOwner;
static int acquired, released, acknowledged;
uint8_t *meoTlsCreate(const char *host, int64_t port, _Bool secure, const char *ca) {
    FakeOwner *owner = calloc(1, sizeof *owner);
    if (!owner) return NULL;
    FakeSession *s = owner->state = &owner->storage;
    s->pause = (int)port - 1;
    ++acquired;
    return (uint8_t *)owner;
}
void meoTlsFree(uint8_t *handle) {
    if (!handle) return;
    FakeSession *s = ((FakeOwner *)handle)->state;
    if (__atomic_load_n(&s->running, __ATOMIC_ACQUIRE)) abort();
    ++released;
    free(handle);
}
int64_t meoTlsPrepare(void *p, int64_t action, int64_t count) {
    ((FakeOwner *)p)->state->action = (int)action;
    return 0;
}
int64_t meoTlsWork(uint8_t *data, int64_t n, const uint8_t *handle, void *cancel) {
    FakeSession *s = ((const FakeOwner *)handle)->state;
    typedef int (*Poll)(void *);
    __atomic_store_n(&s->running, 1, __ATOMIC_RELEASE);
    int result = 1;
    if (s->action == s->pause) {
        int tries = 0;
        while ((*(Poll *)cancel)(cancel) && ++tries < 2000) poll(NULL, 0, 1);
        if (tries == 2000) abort();
        poll(NULL, 0, 1);
        data[0] = 99;
        __atomic_add_fetch(&acknowledged, 1, __ATOMIC_RELEASE);
    } else if (s->action == 1) {
        data[0] = 42;
    } else if (s->action == 2) {
        if (s->partial++) abort();
        result = s->pause == 4 ? -6 : (int)n;
    }
    __atomic_store_n(&s->running, 0, __ATOMIC_RELEASE);
    return result;
}
int64_t drained(void) {
    return acquired == 6 && released == acquired &&
           __atomic_load_n(&acknowledged, __ATOMIC_ACQUIRE) == 4;
}
