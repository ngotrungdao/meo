#ifndef MEO_TYPOGRAPHY_H
#define MEO_TYPOGRAPHY_H
#include <stdint.h>

struct MfLine { int64_t id, width, height, baseline, glyphs, runs, rtl; };
struct MfPage { int64_t lines, caret, anchor, x, y; };
int64_t mf_fallback(void *owner, void *bytes, int64_t capacity, int64_t length);
int64_t mf_grid(void *owner, void *pixels, int64_t capacity, int64_t first, int64_t count, int64_t size);
struct MfPage mf_edit(void *owner, int64_t action, const char *input, int64_t length, int64_t selecting,
                      int64_t x, int64_t y, int64_t size, int64_t width, int64_t height, void *pixels, int64_t capacity);
int64_t mf_value(void *owner, int64_t selection, void *bytes, int64_t capacity);
uint8_t *mf_open(void *bytes, int64_t capacity, int64_t length);
void mf_drop(uint8_t *owner);
struct MfLine mf_render(void *owner, const char *text, int64_t length, int64_t size, int64_t direction);
int64_t mf_cluster(void *owner, int64_t id, int64_t index);
int64_t mf_pixels(void *owner, int64_t id, void *bytes, int64_t capacity);

#endif
