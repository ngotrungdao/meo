#include "badge.h"
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif

static int rejected;
static int ticket;
#ifdef _WIN32
static DWORD WINAPI worker(void *b) {
#else
static void *worker(void *b) {
#endif
    rejected = badge_start() == BADGE_THREAD &&
               !badge_create("worker") && badge_status() == BADGE_THREAD &&
               !badge_copy(b) && badge_status() == BADGE_THREAD &&
               badge_query(b) == BADGE_THREAD && badge_byte(b, 0) == BADGE_THREAD &&
               badge_ticket(b) == BADGE_THREAD && badge_notify(ticket, 1) == BADGE_THREAD &&
               badge_cancel(b) == BADGE_THREAD && badge_count(0) == BADGE_THREAD;
    badge_close(b);
    rejected = rejected && badge_status() == BADGE_THREAD;
    return 0;
}

static int wrong_thread(void *b) {
#ifdef _WIN32
    HANDLE t = CreateThread(NULL, 0, worker, b, 0, NULL);
    if (!t)
        return 0;
    DWORD result = WaitForSingleObject(t, INFINITE);
    if (!CloseHandle(t) || result != WAIT_OBJECT_0)
        return 0;
#else
    pthread_t t;
    if (pthread_create(&t, NULL, worker, b) || pthread_join(t, NULL))
        return 0;
#endif
    return rejected && badge_query(b) == 0;
}

static void close_slot(void **slot) {
    void *owned = *slot;
    *slot = NULL;
    badge_close(owned);
}

static int balanced(void) {
    return badge_count(BADGE_ALLOC) == badge_count(BADGE_FREE) &&
           badge_count(BADGE_OBJECT) == badge_count(BADGE_DEALLOC) &&
           badge_count(BADGE_ATTACH) == badge_count(BADGE_DETACH) &&
           badge_count(BADGE_ACTIVE) == 0;
}

#define REQUIRE(test) do { if (!(test)) { failure = __LINE__; goto done; } } while (0)
int main(void) {
    char label[] = "Meo";
    void *a = NULL, *copy = NULL;
    int failure = 0;
    REQUIRE(badge_start() == 0);
    REQUIRE(!badge_create(NULL) && badge_status() == BADGE_INVALID);
    a = badge_create(label);
    REQUIRE(a != NULL);
    label[0] = 'X';
    REQUIRE(badge_byte(a, 0) == 'M' && badge_byte(a, 3) == BADGE_INVALID);
    ticket = badge_ticket(a);
    REQUIRE(wrong_thread(a) && badge_notify(ticket, 7) == 0);
    copy = badge_copy(a);
    REQUIRE(copy && copy != a && badge_ticket(copy) != ticket);
    close_slot(&a);
    REQUIRE(badge_notify(ticket, 99) == BADGE_STALE && badge_byte(copy, 0) == 'M');
    REQUIRE(badge_query(copy) == 7);
    printf("%d\n", badge_query(copy));
    close_slot(&copy);
    REQUIRE(balanced());
    for (int stage = 1; stage <= 4; ++stage) {
        REQUIRE(!badge_fail_next(stage));
        a = badge_create("fail");
        REQUIRE(!a && badge_status() == (stage < 3 ? BADGE_MEMORY :
                stage == 3 ? BADGE_REGISTRATION : BADGE_EXCEPTION));
        REQUIRE(balanced());
    }
    a = badge_create("Meo");
    REQUIRE(a && !badge_fail_next(4));
    copy = badge_copy(a);
    REQUIRE(!copy && badge_status() == BADGE_EXCEPTION && badge_query(a) == 0);
    ticket = badge_ticket(a);
    REQUIRE(!badge_cancel(a) && badge_cancel(a) == BADGE_CANCELLED);
    REQUIRE(badge_query(a) == BADGE_CANCELLED && badge_notify(ticket, 42) == BADGE_STALE);
    close_slot(&a);
    close_slot(&a);
    a = badge_create("exit");
    REQUIRE(a && badge_notify(ticket, 42) == BADGE_STALE && badge_query(a) == 0);
done:
    close_slot(&copy);
    close_slot(&a);
    if (failure || !balanced()) {
        fprintf(stderr, "badge assertion failed at client.c:%d\n", failure);
        return 1;
    }
    puts("0");
    for (int i = 0; i <= BADGE_ACTIVE; ++i)
        printf("%d\n", badge_count(i));
    return 0;
}
