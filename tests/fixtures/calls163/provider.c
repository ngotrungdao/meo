#include "board.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

struct Item { short width; char *label; int published; };
struct Board { struct Item *item; int generation; };
static unsigned allocations, releases;
static int failure, trace;

#ifndef BOARD_ALLOC
#define BOARD_ALLOC(n) calloc(1, n)
#endif
static void *acquire(size_t bytes) {
    void *p = BOARD_ALLOC(bytes);
    if (p) ++allocations;
    return p;
}
static void drop(void *p) {
    if (!p) abort();
    ++releases;
    free(p);
}
static int stage(int n) {
    if (trace > (INT_MAX - n) / 10) abort();
    trace = trace * 10 + n;
    return n != failure;
}
void boardFail(int n) { failure = n; trace = 0; }
int boardTrace(void) { return trace; }
int boardLive(void) { return (int)(allocations - releases); }

static struct Item *createItem(void) {
    return stage(1) ? acquire(sizeof(struct Item)) : NULL;
}
static int setWidth(struct Item *item, short width) {
    item->width = width;
    return stage(2);
}
static int copyText(struct Item *item, const char *label, int bytes) {
    if (!label || bytes < 0 || bytes > 8 || strlen(label) != (size_t)bytes) abort();
    item->label = acquire((size_t)bytes + 1);
    if (!item->label) return 0;
    memcpy(item->label, label, (size_t)bytes + 1);
    return stage(3);
}
static int adopt(struct Board *board, struct Item *item) {
    if (board->item || !stage(4)) return 0;
    board->item = item;
    return 1;
}
static int seal(struct Item *item) {
    if (!stage(5)) return 0;
    item->published = 1;
    return 1;
}
static void releaseItem(struct Item *item) {
    if (item->label) { stage(7); drop(item->label); }
    stage(8);
    drop(item);
}
static void detach(struct Board *board, struct Item *item) {
    if (!item || board->item != item) abort();
    stage(6);
    board->item = NULL;
    releaseItem(item);
}
static int state(int generation, int *optional) {
    if (optional) abort();
    return generation;
}
#include "calls.h"

struct Board *boardOpen(void) { return acquire(sizeof(struct Board)); }
void boardClose(struct Board *board) {
    if (board->item) detach(board, board->item);
    stage(9);
    drop(board);
}

int boardBuild(struct Board *board, int64_t width, const char *label) {
    if (board->item || board->generation == INT_MAX) return 0;
    struct Item *item = stagedItem(board, width, label);
    if (!item) return 0;
    if (board->item != item || !item->published) abort();
    return ++board->generation;
}

int boardRead(struct Board *board, int key) {
    struct Item *item = board->item;
    if (!item || key != board->generation || !item->published || strcmp(item->label, "abcd")) return -1;
    return item->width;
}

int boardRemove(struct Board *board, int key) {
    if (!board->item || key != board->generation) return 0;
    detach(board, board->item);
    return 1;
}
