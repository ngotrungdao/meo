#include "callback_int64.h"
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

static struct {
    TestPost post;
    TestDone done;
    void *context;
    int64_t stops;
} source;

void *test_idle(TestPost post, void *context, TestDone done) {
    if (source.context) abort();
    source.post = post;
    source.done = done;
    source.context = context;
    return &source;
}

void *test_reject(TestPost post, void *context, TestDone done) {
    (void)done;
    if (post(context, 99) != 0) abort();
    return NULL;
}

void *test_subscribe(TestPost post, void *context, TestDone done) {
    if (post(context, INT64_MIN) || post(context, -7) || post(context, INT64_MAX) ||
        post(context, 0) || post(context, 99) != 1) abort();
    return test_idle(post, context, done);
}

/* Only the isolated helper may deliberately withhold final acknowledgement. */
void test_withhold(void *handle) {
    if (handle != &source || !source.context) abort();
    if (source.post(source.context, 101) != 2) abort();
    ++source.stops;
}

void test_unsubscribe(void *handle) {
    test_withhold(handle);
    void *context = source.context;
    source.context = NULL;
    source.done(context);
}

int64_t test_stops(void) {
    return source.stops;
}

#ifdef _WIN32
static DWORD WINAPI fire(void *unused) {
#else
static void *fire(void *unused) {
#endif
    (void)unused;
    if (source.post(source.context, 42)) abort();
    return 0;
}

/* Failed subscription leaves no source. The mixed fixture awaits the
   owning task to surface that failure instead of posting to a null slot. */
void test_fire_if_registered(void) {
    if (source.context) test_fire();
}

void test_fire(void) {
    if (!source.context) abort();
#ifdef _WIN32
    HANDLE thread = CreateThread(NULL, 0, fire, NULL, 0, NULL);
    if (!thread || WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0 || !CloseHandle(thread)) abort();
#else
    pthread_t thread;
    if (pthread_create(&thread, NULL, fire, NULL) || pthread_join(thread, NULL)) abort();
#endif
}
