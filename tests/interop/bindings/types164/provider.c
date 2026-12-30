#include "vendor.h"
#include <stdarg.h>
#include <string.h>
static unsigned calls, owners, releases;
static struct Cell cell;
struct Pair shift(struct Pair p) { p.first.x += p.delta; return p; }
int total(const int values[], int count) {
    int sum = 0;
    for (int i = 0; i < count; i++) sum += values[i];
    return sum;
}
int mutate(struct TextBox *a, struct TextBox *b, short code) {
    ++calls;
    a->glyph.ch = code < 0 ? 0xd800u : (uint32_t)code;
    return a == b && b->glyph.ch == 65;
}
int invocations(void) { return (int)calls; }
struct Cell *acquire(int kind) {
    if (owners != releases) return 0;
    cell = (struct Cell){.part = {{12, 15, 19}, 5}, .kind = kind};
    if (kind == NUMBER) cell.data.number = 33;
    else cell.data.real = 1.25;
    ++owners;
    return &cell;
}
void dispose(struct Cell *p) {
    if (p != &cell || owners != releases + 1) __builtin_trap();
    ++releases;
}
int inspectCell(const struct Cell *p) { return p ? p->kind : -9; }
int touch(struct Cell *p) { return p->part.slots[0]; }
int measure(int ok, unsigned short *out) { *out = 65535; return ok ? 0 : -1; }
int formatValue(const char *format, ...) {
    if (strcmp(format, "%d %u %.1f")) return -1;
    va_list ap;
    va_start(ap, format);
    int x = va_arg(ap, int);
    unsigned y = va_arg(ap, unsigned);
    double z = va_arg(ap, double);
    va_end(ap);
    return x == -2 && y == 7 && z == 1.5 ? 42 : -2;
}
