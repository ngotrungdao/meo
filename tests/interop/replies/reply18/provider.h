#ifndef MEO_ADVANCED_PROVIDER_H
#define MEO_ADVANCED_PROVIDER_H
#include <stddef.h>
#include <stdint.h>
#ifndef MEO_UTF8_VIEW_DEFINED
#define MEO_UTF8_VIEW_DEFINED
struct meo_utf8_view { const char *bytes; size_t length; };
#endif
struct Point { int64_t x, y; };
struct Rect { struct Point point; uint8_t size[2]; };
struct Tile { uint8_t bytes[8192]; };
int64_t output(int64_t, int (*)(uint64_t, int64_t, int64_t *, uint64_t, uint64_t *), uint64_t);
int64_t pairs(int (*)(uint64_t, int64_t, int64_t *, uint64_t, int64_t *, uint64_t, uint64_t *), uint64_t);
int64_t unique(int (*)(uint64_t, int64_t, int64_t *, uint64_t, uint64_t *), uint64_t);
int64_t selectPerson(uint64_t, int (*)(uint64_t, uint64_t, uint64_t *, uint64_t, uint64_t *), uint64_t);
int64_t adjust(uint64_t, int64_t, int (*)(uint64_t, uint64_t, int64_t, int64_t *), uint64_t);
int64_t people(const uint64_t *, uint64_t, int64_t, int (*)(uint64_t, const uint64_t *, uint64_t, int64_t *), uint64_t);
int64_t children(const uint64_t *, uint64_t, int64_t, int (*)(uint64_t, const uint64_t *, uint64_t, int64_t *), uint64_t);
int64_t chunks(int64_t, int (*)(uint64_t, const uint8_t *, uint64_t, uint8_t *, uint64_t, uint64_t *), uint64_t);
int64_t rectangles(int (*)(uint64_t, const struct Rect *, uint64_t, int64_t *), uint64_t);
int64_t rotate(int64_t, int64_t, int64_t, int64_t, int64_t,
               int (*)(uint64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t *), uint64_t);
int64_t draw(int (*)(uint64_t, struct Tile, struct Tile *), uint64_t);
int64_t samples(int (*)(uint64_t,
                      const int8_t *, uint64_t,
                      const int16_t *, uint64_t,
                      const int32_t *, uint64_t,
                      const int64_t *, uint64_t,
                      const uint8_t *, uint64_t,
                      const uint16_t *, uint64_t,
                      const uint32_t *, uint64_t,
                      const uint64_t *, uint64_t,
                      const _Bool *, uint64_t,
                      const float *, uint64_t,
                      const double *, uint64_t,
                      const uint32_t *, uint64_t,
                      int64_t *), uint64_t);
int64_t rows(int64_t, int (*)(uint64_t, const int64_t *, uint64_t, const uint64_t *, uint64_t, int64_t *), uint64_t);
int64_t points(int (*)(uint64_t, const struct Point *, uint64_t, int64_t *), uint64_t);
int64_t lines(int64_t, int (*)(uint64_t, const struct meo_utf8_view *, uint64_t, int64_t *), uint64_t);
int64_t large(int64_t, int (*)(uint64_t, const uint8_t *, uint64_t, uint8_t *, uint64_t, uint64_t *), uint64_t);
int64_t table(int64_t, int (*)(uint64_t, const uint8_t *, uint64_t, const int64_t *, uint64_t,
                                 const _Bool *, uint64_t, const uint32_t *, uint64_t, int64_t *), uint64_t);
#endif
