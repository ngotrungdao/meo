#include "api.h"
#include <string.h>

_Bool inspect_strings(const char *const *words, const struct vo4_utf8_view_1 *views,
                      const struct vo4_utf8_view_2 *rows, const struct vo4_utf8_view_3 *tree,
                      const char *const *empty, const struct vo4_utf8_view_1 *present,
                      const char *const *absent, const struct vo4_utf8_view_2 *missing,
                      const char *const *again, const struct vo4_utf8_view_1 *same, int64_t n) {
    return n == 2 && words == again && views == same &&
           !strcmp(words[0], "one") && !strcmp(words[1], "") && !words[2] &&
           views[0].length == 3 && !memcmp(views[0].data, "one", 3) &&
           !views[1].length && !views[1].data &&
           rows[0].length == 1 && rows[0].data[0].length == 3 &&
           !memcmp(rows[0].data[0].data, "a\0b", 3) && !rows[1].length && !rows[1].data &&
           tree[0].length == 1 && tree[0].data[0].length == 1 &&
           tree[0].data[0].data[0].length == 2 && !memcmp(tree[0].data[0].data[0].data, "\xc3\xa9", 2) &&
           empty && !empty[0] && present && !absent && !missing;
}
