#include "scalar.h"
#include <math.h>
#include <stdlib.h>

static int active, opened, released, stops;
static char fault;
static Scalar previous;
static uint64_t old_ticket;

static void enter(void) {
    if (active++) abort();
    ++opened;
}
static void leave(void) {
    if (--active) abort();
    ++released;
}

int64_t settled(void) { return !active && opened == released; }

_Bool scalar_accept(int64_t seed, Predicate policy, uint64_t ticket) {
    enter();
    _Bool answer = 1;
    if (policy(ticket, seed, &answer)) {
        if (!answer || policy(ticket, 1, &answer) != 1 || !answer) abort();
        ++stops;
    } else if (answer != (seed > 0)) abort();
    leave();
    return answer;
}

uint32_t bits(uint32_t seed, Scalar policy, uint64_t ticket) {
    enter();
    uint32_t out = 0;
    if (policy(ticket, seed, &out) || out != seed) abort();
    /* Deliberate contract violation used only for stale/wrong-shape probes.
       No address into a call or managed storage survives. */
    previous = policy;
    old_ticket = ticket;
    leave();
    return out;
}

uint32_t letter(uint32_t seed, Scalar policy, uint64_t ticket) {
    enter();
    uint32_t out = 77;
    if (seed == 'a' && fault) seed = fault;
    if (seed == 'X') {
        /* char4 and uint32 have identical C types but different contracts. */
        if (!previous || previous(old_ticket, seed, &out) != 1 ||
            previous(ticket, seed, &out) != 1 || out != 77 ||
            policy(ticket, seed, &out) != 1 || out != 77) abort();
        previous = NULL;
        out = 'Y';
    } else {
        uint32_t input = seed == 'S' ? 0xd800 : seed == 'H' ? 0x110000 : seed;
        int stop = policy(ticket, input, &out);
        if (seed == 'S' || seed == 'H') {
            if (stop != 1 || out != 77 || policy(ticket, 'a', &out) != 1 || out != 77) abort();
            ++stops;
        } else if (stop || out != seed) abort();
        if (seed == 'R') out = 0xdfff;
        if (seed == 'T') out = 0x110000;
    }
    leave();
    return out;
}

double fraction(double seed, FloatMap policy, uint64_t ticket) {
    enter();
    double out;
    if (policy(ticket, seed, &out) || out != 0 || !signbit(out) ||
        policy(ticket, INFINITY, &out) || !isinf(out) ||
        policy(ticket, NAN, &out) || !isnan(out)) abort();
    leave();
    return seed;
}
