#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int sqlite_rows(void *, int64_t);

struct Plane { int64_t count; float *cells; };
static int live_planes;
struct Plane *plane_new(int64_t count) {
    if (sizeof(float) != 4 || count <= 0 || (uint64_t)count > SIZE_MAX / sizeof(float)) return NULL;
    struct Plane *p = malloc(sizeof *p);
    if (!p) return NULL;
    p->cells = calloc((size_t)count, sizeof(float));
    if (!p->cells || (uintptr_t)p->cells % _Alignof(float)) {
        free(p->cells);
        free(p);
        return NULL;
    }
    p->count = count;
    ++live_planes;
    return p;
}
void plane_drop(struct Plane *p) {
    free(p->cells);
    free(p);
    --live_planes;
}
float plane_get(const struct Plane *p, int64_t i) {
    if (i < 0 || i >= p->count) abort();
    return p->cells[i];
}
void plane_set(struct Plane *p, int64_t i, float value) {
    if (i < 0 || i >= p->count) abort();
    p->cells[i] = value;
}

// Offline, single-flight transport. No socket or retained Meo address.
struct Link { int pending; };
static int opened, released, started, acknowledged, cancelled;
struct Link *link_new(void) {
    struct Link *p = calloc(1, sizeof *p);
    if (p) ++opened;
    return p;
}
int link_begin(struct Link *p) {
    if (p->pending) return 0;
    p->pending = 1;
    ++started;
    return 1;
}
int link_finish(struct Link *p, int cancel) {
    if (!p->pending) return 0;
    p->pending = 0;
    ++acknowledged;
    if (cancel) ++cancelled;
    return 1;
}
void link_drop(struct Link *p) {
    if (p->pending) link_finish(p, 1);
    ++released;
    free(p);
}
int balanced(void) {
    return live_planes == 0 && opened == 2 && released == opened &&
           started == 3 && acknowledged == started && cancelled == 2;
}
