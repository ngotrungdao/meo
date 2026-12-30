#ifndef FIXED164B_H
#define FIXED164B_H
#include <stdint.h>
struct Packet { uint8_t bytes[4]; int slots[3]; int tag; };
struct Envelope { struct Packet packet; };
struct Packet shift(struct Packet value);
void change(struct Envelope *box);
struct Ticket;
struct Ticket *ticket(void);
void dropTicket(struct Ticket *t);
#endif
