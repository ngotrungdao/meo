#ifndef TYPES164_H
#define TYPES164_H
#include <stdint.h>
typedef int Number;
typedef Number Coordinate;
struct Point { Coordinate x; unsigned int y; };
struct Pair { struct Point first; int delta; };
struct Glyph { uint32_t ch; };
struct TextBox { struct Glyph glyph; };
struct Pair shift(struct Pair p);
int total(const int values[], int count);
int mutate(struct TextBox *a, struct TextBox *b, short code);
int invocations(void);
enum Choice { EMPTY = -1, NUMBER = 2 };
typedef enum Choice Selection;
union Payload { int number; double real; };
struct Part { int slots[3]; unsigned int level : 3; };
struct Cell { struct Part part; int kind; union Payload data; };
#pragma pack(push, 1)
struct PackedRow { char pad; int n; };
#pragma pack(pop)
struct Padding { char a; char hidden; int b; };
struct Tail { int count; int rest[]; };
struct Cell *acquire(int kind);
void dispose(struct Cell *p);
int inspectCell(const struct Cell *p);
int touch(struct Cell *p);
int measure(int ok, unsigned short *out);
#define ADD_ONE(n) ((n) + 1)
static inline int twice(int x) { return x + x; }
int formatValue(const char *format, ...);
void graph(int ***deep);
int packedSum(struct PackedRow line);
#endif
