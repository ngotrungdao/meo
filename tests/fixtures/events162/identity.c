/* Seed the last usable generations directly. No unbounded retry loops. */
#include <assert.h>
#include <stdio.h>
#include "bindings.c"
#include <provider.c>
#define EV(name) meo_events_listen_events_##name

static unsigned refunds;
static int post(void *context, int64_t ticket) {
    int64_t *wake = context;
    assert(!*wake && ticket > 0);
    *wake = ticket;
    return 0;
}
static void done(void *context) { assert(context); ++refunds; }
static int64_t take(int64_t *wake, int64_t session) {
    int64_t ticket = *wake, key, a, b, c, d, e;
    *wake = 0;
    assert(ticket > 0 && EV(pending)(session) == 1);
    int64_t turn = EV(take)(ticket, &key, &a, &b, &c, &d, &e);
    assert(turn == ticket && key == session && a == 7 && b == 1);
    return turn;
}

int main(void) {
    int64_t x = 0, y = 0;
    EV(channel) *a = EV(start)(post, &x, done);
    assert(a && x && !EV(start)(post, &y, done));
    int64_t first = EV(claim)();
    assert(first == 1 && !EV(claim)());
    EV(channel) *b = EV(start)(post, &y, done);
    int64_t second = EV(claim)();
    assert(b && second == 2 && !EV(start)(post, &y, done));
    int64_t left = take(&x, first), right = take(&y, second);
    EV(finish)(first, right);
    assert(!EV(cancel)(second, left) && EV(byte)(first, right, 0) == -1);
    assert(EV(byte)(first, left, 0) == 'A' && EV(byte)(second, right, 0) == 'B');
    assert(EV(cancel)(first, left) && acknowledged[0] == 1 && !refunds);
    assert(EV(byte)(first, left, 0) == 'A' && !atomic_load(&a->count));
    EV(finish)(first, left);
    EV(stop)(a);
    assert(refunds == 1 && EV(byte)(first, left, 0) == -1);

    /* An unclaimed open can also be destroyed without another allocation. */
    a = EV(start)(post, &x, done);
    assert(a && !a->claimed);
    EV(stop)(a);
    x = 0;
    EV(records)[0].issued = INT32_MAX - 2;
    a = EV(start)(post, &x, done);
    int64_t last = EV(claim)();
    assert(a && last == INT32_MAX && EV(pending)(first) == -2);
    assert(EV(pending)(INT64_MAX) == -2 && EV(pending)(-1) == -2);
    int64_t unchanged = 37;
    assert(!EV(take)(left, &unchanged, NULL, NULL, NULL, NULL, NULL) && unchanged == 37);
    EV(finish)(last, take(&x, last));
    a->sequence = UINT32_MAX - 1;
    command(2);
    command(3);
    assert(x == INT64_MAX && EV(overflow)(last) == 1 && EV(overflow)(second) == 0);
    EV(finish)(last, take(&x, last));
    assert(!EV(pending)(last) && a->sequence == UINT32_MAX);
    EV(stop)(a);
    assert(!EV(start)(post, &x, done) && EV(records)[0].issued == INT32_MAX);
    assert(EV(byte)(second, right, 0) == 'B');
    EV(finish)(second, right);
    EV(stop)(b);
    assert(balance() == 4 && refunds == 4);
    assert(!atomic_load(&EV(records)[0].reserved) && !atomic_load(&EV(records)[1].reserved));
    puts("4");
    return 0;
}
