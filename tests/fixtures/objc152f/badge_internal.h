#ifndef MEO_SAMPLE_BADGE_INTERNAL_H
#define MEO_SAMPLE_BADGE_INTERNAL_H
#include "badge.h"
#include <stddef.h>

typedef struct Badge {
    struct Badge *next;            /* Non-owning registration, entry thread only. */
    void *payload;                 /* One retained native object. */
    const unsigned char *bytes;    /* View into payload, invalidated before release. */
    size_t length;
    int value, ticket;
} Badge;

extern int badge_counts[BADGE_ACTIVE + 1];
int payload_init(Badge *b, const void *label, int fault);
int payload_subscribe(Badge *b, int fault);
int payload_deliver(Badge *b, int value);
void payload_detach(Badge *b);
void payload_release(Badge *b);
#endif
