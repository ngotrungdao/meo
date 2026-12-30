/* Check the generated channel's own allocation separately from the runtime. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int reject, channels;
static void *channel_create(size_t n, size_t size) {
    if (reject) return NULL;
    void *p = calloc(n, size);
    if (p) ++channels;
    return p;
}
static void channel_destroy(void *p) {
    if (p) --channels;
    free(p);
}
#define calloc channel_create
#define free channel_destroy
#include "bindings.c"
#undef free
#undef calloc

int tree_main(int, char **);
static void balanced(void) {
    if (channels || !treeBalanced()) abort();
    fputs("native live 0\n", stderr);
}
int main(int argc, char **argv) {
    reject = argc > 1 && !strcmp(argv[1], "channel");
    if (atexit(balanced)) return 2;
    return tree_main(argc, argv);
}
