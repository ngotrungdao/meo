/* Model time spent setting up or launching without sleeping in the test. */
#include "process/native/process.h"

static int snapshots, launches, drops;
static int64_t checkpoint_clock(void) {
    const char *at = getenv("MEO_TEST_EXPIRE");
    return ++snapshots >= atoi(at) ? 5000 : 0;
}
static int64_t checkpoint_start(void *child, const void *bytes, int64_t size, int64_t count) {
    if (snapshots != 2) abort();
    ++launches;
    return meoChildStart(child, bytes, size, count);
}
static void checkpoint_drop(uint8_t *child) {
    meoChildDrop(child);
    ++drops;
    fprintf(stderr, "checkpoints=%d starts=%d drops=%d\n", snapshots, launches, drops);
}
#define meoChildClock checkpoint_clock
#define meoChildStart checkpoint_start
#define meoChildDrop checkpoint_drop
