#include <stddef.h>
#include <stdint.h>

struct meo_utf8_view_1 { const unsigned char *data; size_t length; };
struct meo_utf8_view_2 { const struct meo_utf8_view_1 *data; size_t length; };
struct meo_utf8_view_3 { const struct meo_utf8_view_2 *data; size_t length; };

_Bool inspect_strings(const char *const *, const struct meo_utf8_view_1 *,
                      const struct meo_utf8_view_2 *, const struct meo_utf8_view_3 *,
                      const char *const *, const struct meo_utf8_view_1 *,
                      const char *const *, const struct meo_utf8_view_2 *,
                      const char *const *, const struct meo_utf8_view_1 *, int64_t);
