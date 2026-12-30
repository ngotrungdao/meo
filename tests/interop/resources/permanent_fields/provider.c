/* Static tokens let the test catch a missing or duplicate release
   independently of the runtime heap ledger. Never reuse an address. */
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <poll.h>
#endif

static uint8_t field_tokens[16];
static atomic_int field_opened, field_released, field_waiting, field_permits;
enum { TOKEN_OPEN = 1, TOKEN_BUSY, TOKEN_CLOSED };
static atomic_int field_states[16];

uint8_t *field_open(int64_t value) {
    if (!value) return NULL;
    int i = field_opened++;
    if (i >= 16 || value < 1 || value > 255) abort();
    field_tokens[i] = (uint8_t)value;
    field_states[i] = TOKEN_OPEN;
    return &field_tokens[i];
}

uint8_t *field_copy(void *item, int64_t delta) {
    if (!item || delta != 1) abort();
    return field_open(*(const uint8_t *)item + delta);
}

int64_t field_pair(uint8_t *data, int64_t size, const uint8_t *left, const uint8_t *right) {
    if (size != 1 || !left || !right || left == right) abort();
    data[0] = (uint8_t)(*left + *right);
    return 1;
}

void field_drop(uint8_t *p) {
    if (atomic_exchange(&field_states[p - field_tokens], TOKEN_CLOSED) != TOKEN_OPEN) abort();
    ++field_released;
}

int64_t field_opens(void) { return field_opened; }
int64_t field_drops(void) { return field_released; }
int64_t field_started(void) { return field_waiting; }
void field_resume(void) { ++field_permits; }

int64_t field_work(uint8_t *data, int64_t size, const uint8_t *p, void *context) {
    atomic_int *state = &field_states[p - field_tokens];
    if (size != 1 || !context || atomic_exchange(state, TOKEN_BUSY) != TOKEN_OPEN) abort();
    if (*p == 99) {
        /* Keep access outstanding until both the owner and the runtime
           have withdrawn delivery. The last read must precede release. */
        typedef int (*Poll)(void *);
        Poll active = *(Poll *)context;
        int ticket = ++field_waiting;
        for (int i = 0; field_permits < ticket || active(context); ++i) {
            if (i == 2000) abort();
#ifdef _WIN32
            Sleep(1);
#else
            (void)poll(NULL, 0, 1);
#endif
        }
    }
    data[0] = *p;
    if (atomic_exchange(state, TOKEN_OPEN) != TOKEN_BUSY) abort();
    return 1;
}
