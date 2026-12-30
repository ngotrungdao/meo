/* Fixture instrumentation shared by the Apple implementation and C control.
   Object allocation/deallocation are observed independently of the bridge. */
#include <stdlib.h>
#include <string.h>
#include "bindings.h"
static int made, destroyed, owners, pools, buffers, retains, releases, transfers;
static int pool_count, nested, calls, failed, attempt, order, reuse, reused, close_error;
static union { int64_t align; unsigned char data[64]; } slot;
static int slot_busy;

int ticket_trial_mode(void) {
    const char *s = getenv("MEO_TICKET_TRIAL");
    return s ? atoi(s) : 0;
}
int ticket_audit(int key) {
    int values[] = {made - destroyed, owners, pools, buffers, retains, releases, transfers,
                    made, destroyed, pool_count, nested, calls, failed, order, reused, slot_busy};
    return key >= 0 && key < 16 ? values[key] : -1;
}
void ticket_fault(int site) {
    failed = 0;
    attempt = site;
    calls = 0;
    close_error = site == -1;
    order = 0;
}
int fault_at(const char *site) {
    if (++calls != attempt) return 0;
    failed = (int)strlen(site);
    return 1;
}
void event_pool_enter(void) { pools++; pool_count++; }
void event_pool_leave(void) {
#ifndef __OBJC__
    mc_drain();
#endif
    pools--;
}
void event_owner_open(void) { owners++; }
void event_owner_close(void) { owners--; }
void event_buffer_open(void) { buffers++; }
void event_buffer_close(void) { buffers--; }
void event_retain(void) { retains++; }
void event_release(void) { releases++; }
void event_transfer(void) { transfers++; }

void ticket_reuse_buffer(void) { reuse = 2; }
void *test_alloc(size_t n) {
    if (reuse && !slot_busy && n <= sizeof slot) {
        reuse--;
        reused++;
        slot_busy = 1;
        return slot.data;
    }
    return malloc(n);
}
void test_free(void *p) {
    if (p != slot.data) free(p);
    else {
        if (!slot_busy) abort();
        slot_busy = 0;
    }
}
int close_status(void *ticket) {
    long value = ((DemoTicket *)ticket)->_value;
    order = (order % 1000) * 10 + (int)(value % 10);
    return close_error ? -13 : 0;
}
