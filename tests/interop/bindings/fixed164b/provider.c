#include "vendor.h"
#include <stdlib.h>

struct Ticket { int value; };
static unsigned owners, releases;
struct Ticket *ticket(void) {
    struct Ticket *t = calloc(1, sizeof *t);
    if (t) ++owners;
    return t;
}
void dropTicket(struct Ticket *t) { ++releases; free(t); }

struct Packet shift(struct Packet value) {
    value.slots[2] += value.bytes[3];
    value.bytes[3] = 0;
    return value;
}
void change(struct Envelope *box) {
    box->packet.slots[0] = -42;
    box->packet.bytes[0] = 255;
}
