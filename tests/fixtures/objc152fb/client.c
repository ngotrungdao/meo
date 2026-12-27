#include "trial.h"
#include <stdio.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif

static int blocked;
#ifdef _WIN32
static DWORD WINAPI worker(void *owner) {
#else
static void *worker(void *owner) {
#endif
    blocked = trial_start() == -5 && !trial_open(0) && trial_status() == -5 &&
              trial_call(owner, 2, 0, 1000, 0, 0).status == -5;
    trial_close(owner);
    return 0;
}

static int wrong_thread(struct Trial *t) {
#ifdef _WIN32
    HANDLE h = CreateThread(NULL, 0, worker, t, 0, NULL);
    if (!h)
        return 0;
    DWORD rc = WaitForSingleObject(h, INFINITE);
    return CloseHandle(h) && rc == WAIT_OBJECT_0 && blocked;
#else
    pthread_t thread;
    return !pthread_create(&thread, NULL, worker, t) && !pthread_join(thread, NULL) && blocked;
#endif
}

static int empty(struct Answer a, int status) {
    return a.status == status && !a.present && !a.integer && a.real == 0;
}

#define REQUIRE(x) do { if (!(x)) { failed = __LINE__; goto done; } } while (0)
#define CALL(op, x, y) trial_call(t, op, x, y, 1.625f, 2.0)
int main(void) {
    int failed = 0;
    struct Trial *t = NULL, *other = NULL;
    REQUIRE(!trial_start() && !trial_start() && !trial_live());
    REQUIRE(empty(CALL(1, 0, 0), -1));
    int faults[] = {0, -9, -9, -9, -3, -2};
    for (int i = 1; i <= 5; ++i) {
        t = trial_open(i);
        REQUIRE(!t && trial_status() == faults[i] && !trial_live());
        t = trial_open(0);
        REQUIRE(t && !trial_status() && CALL(1, 0, 0).integer == 21);
        trial_close(t);
        t = NULL;
        REQUIRE(!trial_live());
    }
    t = trial_open(0);
    other = trial_open(0);
    REQUIRE(t && other && wrong_thread(t));
    struct Answer c = CALL(0, 0, 0), get = CALL(1, 0, 0);
    REQUIRE(empty(CALL(2, 0, 41), 0));
    struct Answer after = CALL(1, 0, 0), sum = CALL(3, -1, 43);
    struct Answer yes = CALL(4, 0, 41), no = CALL(4, 0, -1), scale = CALL(5, 0, 0);
    struct Answer some = CALL(6, 1, 0), none = CALL(6, 0, 0);
    struct Answer error = CALL(7, 1, 0), zero = CALL(7, 0, 0);
    struct Answer valid[] = {c, get, after, sum, yes, no, scale, some, zero};
    for (size_t i = 0; i < sizeof(valid) / sizeof(*valid); ++i)
        REQUIRE(!valid[i].status && valid[i].present == 1);
    REQUIRE(empty(none, 0) && empty(error, -4) && zero.integer == 0);
    REQUIRE(trial_call(other, 1, 0, 0, 0, 0).integer == 21);
    REQUIRE(empty(CALL(3, 1, INT64_MAX), -8) && empty(CALL(3, -1, INT64_MIN), -8));
    REQUIRE(CALL(3, -1, INT64_MAX).integer == INT64_MAX - 1);
    int rejected[] = {-1, -1, -6, -3, -6, -3, -7, -7, -7, -6, -6, -7};
    for (int i = 0; i < 12; ++i)
        REQUIRE(empty(CALL(i + 8, 0, 0), rejected[i]));
    REQUIRE(CALL(1, 0, 0).integer == 41);
    REQUIRE(empty(CALL(2, 0, 0), 0));
    struct Answer cleared = CALL(1, 0, 0);
    REQUIRE(!cleared.status && cleared.present == 1 && !cleared.integer);
    printf("%lld\n%lld\n%lld\n%lld\n%lld\n%lld\n%.17g\n%lld\n%d\n%d\n%lld\n",
           (long long)c.integer, (long long)get.integer, (long long)after.integer,
           (long long)sum.integer, (long long)yes.integer, (long long)no.integer,
           scale.real, (long long)some.integer, none.present, error.status, (long long)zero.integer);
done:
    trial_close(other);
    trial_close(t);
    if (failed || trial_live()) {
        fprintf(stderr, "client.c:%d native balance %d\n", failed, trial_live());
        return 1;
    }
    puts("0");
    return 0;
}
