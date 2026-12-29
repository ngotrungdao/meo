#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
static int live, refuse;
static void *take(size_t size) {
    if (refuse) { refuse = 0; return NULL; }
    void *p = calloc(1,size);
    if (p) ++live;
    return p;
}
static void release(void *p) {
    if (p) --live;
    free(p);
}
#define MF_ALLOC take
#define MF_FREE release
#include "line.c"

static void report(void) { fprintf(stderr,"native final %d\n",live); }
void mf_track(void) { if (atexit(report)) abort(); }
void mf_deny(void) { refuse = 1; }
int64_t mf_read(void *bytes, int64_t capacity) {
    FILE *file = fopen("Amiri-Regular.ttf","rb");
    if (!file) abort();
    size_t n = fread(bytes,1,(size_t)capacity,file);
    if (!feof(file) || fclose(file)) abort();
    return (int64_t)n;
}
