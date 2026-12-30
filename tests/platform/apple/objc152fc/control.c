/* Independent portable oracle. No Objective-C implementation is linked. */
#include "bindings.h"
#include <stdlib.h>
static int live;
void *button_open(int fail) {
    if (fail == 1)
        return NULL;
    int64_t *value = malloc(sizeof(*value));
    if (value) {
        ++live;
        *value = 21;
        if (fail) {
            button_close(value);
            return NULL;
        }
    }
    return value;
}
void button_close(void *value) {
    if (value) {
        --live;
        free(value);
    }
}
int button_live(void) { return live != 0; }
static struct MbAnswer number(int64_t n) { return (struct MbAnswer){0, n, 0}; }
struct MbAnswer mb_DemoButton_c_defaultValue(void) { return number(21); }
struct MbAnswer mb_DemoButton_i_value(void *s) { return number(*(int64_t *)s); }
struct MbAnswer mb_DemoButton_i_setValue_(void *s, int64_t n) {
    *(int64_t *)s = n;
    return number(0);
}
struct MbAnswer mb_DemoButton_i_add_to_(void *s, int x, int64_t y) {
    (void)s;
    if ((x > 0 && y > INT64_MAX - x) || (x < 0 && y < INT64_MIN - x))
        return (struct MbAnswer){-4, 0, 0};
    return number(x + y);
}
struct MbAnswer mb_DemoButton_i_matchesNumber_(void *s, int64_t n) {
    return number(*(int64_t *)s == n);
}
struct MbAnswer mb_DemoButton_i_scale_by_(void *s, float x, double y) {
    (void)s;
    return (struct MbAnswer){0, 0, x * y};
}
