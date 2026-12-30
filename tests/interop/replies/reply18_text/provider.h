#ifndef MEO_TEXT_ROWS_H
#define MEO_TEXT_ROWS_H
#include <stddef.h>
#include <stdint.h>
#ifndef MEO_UTF8_VIEW_DEFINED
#define MEO_UTF8_VIEW_DEFINED
struct meo_utf8_view { const char *bytes; size_t length; };
#endif
int64_t labels(int64_t, int (*)(uint64_t, const struct meo_utf8_view *, uint64_t, int64_t *), uint64_t);
#endif
