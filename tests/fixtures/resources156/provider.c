#include "vendor.h"
#include "support.h"
#include <stdlib.h>

struct Node { struct Node *parent; int id, children; };
static int live, order, entries, acquired, freed;

static void check_nodes(void) {
    if (live || acquired != freed) abort();
}
static int create(struct Node *parent, struct Node **out, int fault) {
    static int registered;
    if (!registered) {
        if (atexit(check_nodes)) abort();
        registered = 1;
    }
    if (fault == 1) return 11;
    if (fault == 3) return 0;
    struct Node *n = malloc(sizeof *n);
    if (!n) return 11;
    if (parent) ++parent->children;
    *n = (struct Node){parent, parent ? parent->id + 1 : 1, 0};
    ++live;
    ++acquired;
    *out = n;
    return fault == 2 ? 12 : 0;
}

int open_root(struct Node **out, int fault) { return create(NULL, out, fault); }
int open_leaf(struct Node *parent, struct Node **out, int fault) {
    return create(parent, out, fault);
}
int read_node(struct Node *node) { return node->id; }
void release_node(struct Node *node) {
    if (!live || node->children) abort();
    if (node->parent) --node->parent->children;
    order = order * 10 + node->id;
    --live;
    ++freed;
    free(node);
}
int consume_node(struct Node *node, int fail) {
    if (fail) return 17;
    release_node(node);
    return 0;
}
int released(void) {
    int result = live || acquired != freed ? -1 : order;
    order = 0;
    return result;
}
int transform(const unsigned char *src, int n, unsigned char *dst, int cap, int *written, int mode) {
    ++entries;
    if (!src || !dst || src == dst || (uintptr_t)src % 4 || (uintptr_t)dst % 4) abort();
    if (n > cap) return 5;
    if (n) memcpy(dst, src, (size_t)n);
    if (mode == 4) return 0; /* Forgot to supply a count. */
    *written = mode == 2 ? cap + 1 : mode == 3 ? -1 : n;
    return mode == 1 ? 7 : 0;
}
int calls(void) { return entries; }

#include "registry.h"
#include "storage.h"
