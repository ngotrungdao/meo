#include <stdio.h>
#include <stddef.h>
#include <assert.h>
#include <provider.c>

int main(void) {
    struct Pair original = {{40, 3}, 2};
    struct Pair result = shift(original);
    int values[] = {10, 32};
    assert(result.first.x == 42 && original.first.x == 40 && total(values, 2) == 42);
    struct TextBox box = {{0}};
    assert(mutate(&box, &box, 65) && invocations() == 1);
    assert(ADD_ONE(41) == 42 && twice(21) == 42 && formatValue("%d %u %.1f", -2, 7u, 1.5f) == 42);
    unsigned short out = 12;
    assert(measure(0, &out) == -1 && measure(1, &out) == 0 && out == 65535);
    struct Cell *p = acquire(NUMBER);
    assert(inspectCell(NULL) == -9 && inspectCell(p) == NUMBER);
    assert(touch(p) == 12 && p->part.slots[2] == 19 && p->data.number == 33);
    assert(p->part.level == 5);
    p->part.level = 7;
    p->part.slots[0] = p->data.number = 42;
    assert(p->part.level == 7 && touch(p) == 42 && p->data.number == 42);
    dispose(p);
    p = acquire(77);
    assert(p->kind == 77 && p->data.real == 1.25);
    dispose(p);
    assert(owners == 2 && releases == owners);
    printf("%u %u %u %u %u %u %u %u %u %u %u %u\n",
           (unsigned)sizeof(struct Pair), (unsigned)_Alignof(struct Pair),
           (unsigned)offsetof(struct Pair, delta), (unsigned)sizeof(struct Part),
           (unsigned)sizeof(struct Cell), (unsigned)offsetof(struct Cell, data),
           (unsigned)sizeof(struct PackedRow), (unsigned)offsetof(struct PackedRow, n),
           (unsigned)sizeof(enum Choice), (unsigned)((enum Choice)-1 < 0),
           (unsigned)sizeof(struct Padding), (unsigned)sizeof(struct Tail));
    return 0;
}
