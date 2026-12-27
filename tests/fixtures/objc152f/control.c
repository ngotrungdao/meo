/* Portable control with the same payload lifetime and error contract. */
#include "badge_internal.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    void (*observer)(Badge *, int);
    unsigned char bytes[];
} Payload;

static void update(Badge *b, int value) { b->value = value; }

int payload_init(Badge *b, const void *label, int fault) {
    if (b->length > (size_t)-1 - sizeof(Payload))
        return BADGE_MEMORY;
    Payload *item = calloc(1, sizeof(Payload) + b->length);
    if (!item)
        return BADGE_MEMORY;
    b->payload = item;
    ++badge_counts[BADGE_OBJECT];
    if (fault == 2)
        return BADGE_MEMORY;
    if (b->length)
        memcpy(item->bytes, label, b->length);
    b->bytes = item->bytes;
    return 0;
}
int payload_subscribe(Badge *b, int fault) {
    if (fault == 3)
        return BADGE_REGISTRATION;
    ((Payload *)b->payload)->observer = update;
    return fault == 4 ? BADGE_EXCEPTION : 0;
}
int payload_deliver(Badge *b, int value) {
    ((Payload *)b->payload)->observer(b, value);
    return 0;
}
void payload_detach(Badge *b) {
    ((Payload *)b->payload)->observer = NULL;
}
void payload_release(Badge *b) {
    free(b->payload);
    b->payload = NULL;
    ++badge_counts[BADGE_DEALLOC];
}
