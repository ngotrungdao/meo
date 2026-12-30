/* Test package. The vendor may fail after opening a handle. A failed
   finalize consumes the statement. A busy close retains the connection. */
#include <errno.h>
#include <stdlib.h>
#include <string.h>

struct DemoChild {
    struct DemoChild *next;
    int id;
};
struct DemoOwner {
    struct DemoChild *head;
    int fault;
};
static int demo_live, demo_primary, demo_secondary, demo_progress, demo_order;
static int demo_retry, demo_published;
static int demo_dispose(struct DemoOwner *owner) {
    if (owner->head) return 5;
    free(owner);
    --demo_live;
    demo_order = demo_order * 10 + 1;
    return 0;
}
static void demo_drain(struct DemoOwner *owner) {
    while (owner->head) {
        struct DemoChild *child = owner->head;
        owner->head = child->next;
        demo_order = demo_order * 10 + child->id;
        if (child->id == 3 && (owner->fault == 6 || owner->fault == 7)) demo_secondary = 19;
        free(child);
        --demo_live;
        errno = 0;
    }
}
static void demo_final(struct DemoOwner *owner) {
    demo_drain(owner);
    if (demo_dispose(owner)) abort();
}
static struct DemoOwner *demo_start(int fault) {
    demo_primary = demo_secondary = demo_progress = demo_order = demo_retry = 0;
    demo_published = 99;
    if (demo_live) abort();
    if (fault == 1) { demo_primary = 1; return NULL; }
    struct DemoOwner *owner = calloc(1, sizeof *owner);
    if (!owner) { demo_primary = ENOMEM; return NULL; }
    ++demo_live;
    owner->fault = fault;
    return owner;
}
static int demo_work(struct DemoOwner *owner) {
    for (int i = 2; i <= 3; ++i) {
        if (owner->fault == i) { demo_primary = i; return -1; }
        struct DemoChild *child = malloc(sizeof *child);
        if (!child) { demo_primary = ENOMEM; return -1; }
        ++demo_live;
        *child = (struct DemoChild){owner->head, i};
        owner->head = child;
        ++demo_progress;
    }
    if (demo_dispose(owner) != 5) abort();
    demo_retry = 1;
    /* Snapshot the failure before cleanup overwrites errno. */
    if (owner->fault == 4 || owner->fault == 6) {
        errno = EIO;
        demo_primary = errno;
        return -1;
    }
    if (owner->fault == 8) { demo_primary = 8; return -1; } /* cancelled */
    unsigned char *stage = owner->fault == 5 ? NULL : malloc(1);
    if (!stage) { demo_primary = 5; return -1; }
    ++demo_live;
    *stage = 42;
    demo_published = *stage;
    free(stage);
    --demo_live;
    return 0;
}
static int demo_result(int fault) {
    int primary = fault == 4 || fault == 6 ? EIO : fault == 7 ? 0 : fault;
    int progress = fault == 1 || fault == 2 ? 0 : fault == 3 ? 1 : 2;
    int order = fault == 1 ? 0 : fault == 2 ? 1 : fault == 3 ? 21 : 321;
    return !demo_live && demo_primary == primary && demo_progress == progress &&
        demo_order == order && demo_retry == (progress == 2) &&
        demo_secondary == (fault == 6 || fault == 7 ? 19 : 0) &&
        demo_published == (primary ? 99 : 42);
}
