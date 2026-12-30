/* Test-only signal delivery at deterministic OS boundaries. */
#include "process/native/process.h"
static int checks, starts, drops, fired;
static const char *step(void) { return getenv("BIND_STEP"); }
static void trigger(void) {
    if (fired++) abort();
#ifdef _WIN32
    /* Only this test's new process group can receive the event. */
    if (!GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, GetCurrentProcessId())) abort();
    for (int i = 0; i < 2000 && !meoInterrupted(); ++i) Sleep(1);
#else
    if (raise(!strcmp(step(), "after") ? SIGTERM : SIGINT)) abort();
#endif
    if (!meoInterrupted()) abort();
}
static int64_t probe_checkpoint(void) {
    if (++checks == 2 && (!strcmp(step(), "before") || !strcmp(step(), "publish"))) trigger();
    return meoInterrupted();
}
static int64_t probe_start(void *child, const void *bytes, int64_t size, int64_t count) {
    ++starts;
    int64_t result = meoChildStart(child, bytes, size, count);
    if (!result && !strcmp(step(), "after")) trigger();
    return result;
}
static int64_t probe_read(void *child, int64_t stream, void *out, int64_t n, int64_t at, int64_t length) {
    int64_t result = meoChildRead(child, stream, out, n, at, length);
    if (result > 0 && !fired && !strcmp(step(), "drain")) trigger();
    return result;
}
static void probe_drop(uint8_t *child) {
    meoChildDrop(child);
    fprintf(stderr, "starts=%d drops=%d\n", starts, ++drops);
}
#define meoInterrupted probe_checkpoint
#define meoChildStart probe_start
#define meoChildRead probe_read
#define meoChildDrop probe_drop
