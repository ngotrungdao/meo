#include <stdint.h>

typedef int (*TestPost)(void *, int64_t);
typedef void (*TestDone)(void *);

void *test_subscribe(TestPost post, void *context, TestDone done);
void *test_reject(TestPost post, void *context, TestDone done);
void *test_idle(TestPost post, void *context, TestDone done);
void test_unsubscribe(void *handle);
void test_withhold(void *handle);
void test_fire(void);
void test_fire_if_registered(void);
int64_t test_stops(void);
