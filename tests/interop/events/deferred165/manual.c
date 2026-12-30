/* Handwritten control for the inout protocol. */
#include "manual.h"
#include <string.h>

int64_t manualWork(uint8_t *data, int64_t n, const struct Port *p, void *context) {
    typedef int (*Poll)(void *);
    if (!context || !p || n < 0 || n > 16) return -6;
    Poll alive = *(Poll *)context;
    if (!alive(context)) return -6;
    if (!n) return 0;
    uint8_t *slot = NULL;
    uint64_t token = reserveSlot(p, n, &slot);
    if (!token) return -6;
    int64_t result = -6;
    uintptr_t a = (uintptr_t)data, b = (uintptr_t)slot;
    if (a && b && !(b % 8) && a <= UINTPTR_MAX - n && b <= UINTPTR_MAX - n &&
        (a + n <= b || b + n <= a)) {
        memcpy(slot, data, (size_t)n);
        int status = alive(context) ? submitSlot(p, token, n, 3) : 0;
        if (status) {
            int complete = 0;
            for (int i = 0; status == 1 && i < 4096 && alive(context); i++) {
                int64_t prefix = -1;
                uint64_t event = 0;
                int rc = nextSlot(p, token, &event, &prefix);
                if (rc == 0 || (rc == 1 && token != event)) continue;
                if (rc == 1) {
                    complete = 1;
                    if (prefix >= 0 && prefix <= n) result = prefix;
                }
                break;
            }
            if (!complete) cancelSlot(p, token);
            drainSlot(p, token);
            if (!alive(context)) result = -6;
            if (result > 0) memcpy(data, slot, (size_t)result);
        }
    }
    retireSlot(p, token);
    return result;
}
