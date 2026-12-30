#include <stdlib.h>
#include <string.h>
#include "bindings.h"
enum {
    MADE, DESTROYED, CREATED, RELEASED, OBSERVERS, PROVIDER_REFS, QUEUED,
    DELIVERED, SUPPRESSED, PRESENT, ABSENT, REUSED, DETACHED, OWNERS, POOLS, ATTEMPTS,
    COUNT
};
static int counts[COUNT], fail;
int panel_count(int key) { return key >= 0 && key < COUNT ? counts[key] : -1; }
void panel_fail(int site) { fail = site; }
int panel_mode(void) {
    const char *s = getenv("MEO_PANEL_MODE");
    return s ? atoi(s) : 0;
}
int panel_fault(const char *name) {
    if ((!strcmp(name, "prepare") && fail == 1) || (!strcmp(name, "listener") && fail == 2)
        || (!strcmp(name, "publish") && fail == 4)) {
        fail = 0;
        return 1;
    }
    return 0;
}
void panel_event(const char *name) {
    if (!strcmp(name, "owner_open")) counts[OWNERS]++;
    if (!strcmp(name, "owner_close")) counts[OWNERS]--;
    if (!strcmp(name, "listener_open")) counts[CREATED]++;
    if (!strcmp(name, "listener_close")) counts[RELEASED]++;
    if (!strcmp(name, "delivered")) counts[DELIVERED]++;
    if (!strcmp(name, "suppressed")) counts[SUPPRESSED]++;
    if (!strcmp(name, "pool_enter")) counts[POOLS]++;
    if (!strcmp(name, "pool_leave")) counts[POOLS]--;
}
