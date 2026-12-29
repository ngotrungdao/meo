#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "sqlite3.h"
static int live, deny;
static void *take(size_t n) {
    if (deny) { deny = 0; return NULL; }
    void *p = calloc(1,n);
    if (p) ++live;
    return p;
}
static void release(void *p) { if (p) --live; free(p); }
#define calloc(n,s) take((n)*(s))
#define malloc take
#define free release
#include "db.c"
#include "model.c"
#undef free
#undef malloc
#undef calloc
static void report(void) {
    fprintf(stderr,"owners %d SQLite peak %lld final %lld\n",live,
        (long long)sqlite3_memory_highwater(0),(long long)sqlite3_memory_used());
    if (live || sqlite3_memory_used()) abort();
}
void data_track(void) { if (atexit(report)) abort(); }
void data_deny(void) { deny=1; }
