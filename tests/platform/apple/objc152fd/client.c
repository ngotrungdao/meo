/* Direct C caller. Check every staged failure against the live source. */
#include "bindings.h"
#include <assert.h>
#include <stdio.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif

typedef struct MbOwner_DemoTicket Owner;
#define open_ticket mb_DemoTicket_c_newTicket_
#define initialize mb_DemoTicket_i_initWithNumber_
#define close_ticket mb_release_DemoTicket
#define copy_ticket mb_DemoTicket_i_copyTicket
#define accept mb_DemoTicket_c_accept_
#define temporary mb_retain_DemoTicket_c_temporary_
#define alias mb_retain_DemoTicket_i_alias
#define get(t) mb_DemoTicket_i_value(t).integer
#define bytes mb_DemoTicket_i_bytes

#ifdef _WIN32
static DWORD WINAPI wrong_thread(void *ctx)
#else
static void *wrong_thread(void *ctx)
#endif
{
    Owner *empty = NULL;
    assert(open_ticket(1, &empty) == -5 && !empty);
    assert(accept((Owner *)ctx) == -4294967296LL);
    return 0;
}

static void baseline(int n) {
    assert(ticket_audit(0) == n && ticket_audit(1) == n && !ticket_audit(2) && !ticket_audit(3) && !ticket_audit(15));
}
static int scenario(int op, Owner *src) {
    Owner *dst = NULL;
    unsigned char *data = NULL;
    int status;
    switch (op) {
    case 0: status = open_ticket(7, &dst); break;
    case 1: status = initialize(-2, &dst); break;
    case 2: status = copy_ticket(src, &dst); break;
    case 3: status = alias(src, &dst); break;
    case 4: status = temporary(9, &dst); break;
    default: status = bytes(src, &data); break;
    }
    assert(!ticket_audit(2) && (status == 0 || status == -9));
    assert(!status || (!dst && !data));
    int acquired = dst != NULL || data != NULL;
    if (dst) {
        assert(get(dst) == (op == 1 ? 42 : op == 4 ? 9 : 7));
        assert(!close_ticket(dst));
    }
    if (data) {
        assert(mb_byte_count(data) == 3 && data[0] == 65 && !data[1] && data[2] == 90);
        mb_free_bytes(data);
    }
    assert(get(src) == 7);
    baseline(1);
    return acquired;
}

int main(void) {
    Owner *src = NULL, *other = NULL;
    assert(!open_ticket(7, &src) && src);
#ifdef _WIN32
    HANDLE child = CreateThread(NULL, 0, wrong_thread, src, 0, NULL);
    assert(child && WaitForSingleObject(child, 8000) == WAIT_OBJECT_0 && CloseHandle(child));
#else
    pthread_t child;
    assert(!pthread_create(&child, NULL, wrong_thread, src) && !pthread_join(child, NULL));
#endif
    assert(get(src) == 7 && !ticket_audit(6));
    baseline(1);
    int sites = 0;
    for (int op = 0; op < 6; ++op) {
        ticket_fault(0);
        assert(scenario(op, src));
        int count = ticket_audit(11);
        assert(count > 0 && count <= 10);
        for (int i = 1; i <= count; i++) {
            ticket_fault(i);
            int acquired = scenario(op, src);
            assert(ticket_audit(12) > 0);
            /* A failed auxiliary object in the inner pool is independent. */
            assert(!acquired || (op == 4 && (i == 2 || i == 3)));
            sites++;
        }
    }
    ticket_fault(1);
    assert(accept(src) == -4294967296LL && get(src) == 7);
    sites++;
    ticket_fault(0);
    assert(!accept(src));
    baseline(0);
    assert(!open_ticket(9, &other) && accept(other) == -9);
    baseline(0);
    assert(!open_ticket(55, &src));
    other = NULL;
    assert(copy_ticket(src, &other) == -1 && !other && get(src) == 55);
    assert(mb_DemoTicket_i_linkCycle(src).integer == 1);
    assert(!mb_DemoTicket_i_unlinkCycle(src).status);
    assert(!close_ticket(src));
    baseline(0);
    assert(!open_ticket(66, &src));
    unsigned char *out = NULL;
    assert(bytes(src, &out) == -8 && !out);
    assert(!close_ticket(src));
#ifdef __APPLE__
    src = NULL;
    assert(open_ticket(-3, &src) == -4 && !src);
    assert(initialize(-3, &src) == -4 && !src);
    assert(!open_ticket(13, &src) && accept(src) == -4294967295LL);
    baseline(0);
#endif
    ticket_fault(-1);
    assert(!open_ticket(4, &src) && close_ticket(src) == -13);
    baseline(0);
    printf("%d", sites);
    for (int i = 0; i < 16; i++) printf(" %d", ticket_audit(i));
    printf("\n");
    return 0;
}
