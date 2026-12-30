/* Independent handwritten oracle. The fixture uses native storage only. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static int at, count, persistent;
static void *allocate(size_t size) {
    ++count;
    if (at && (count == at || (persistent && count > at))) return NULL;
    return calloc(1, size);
}
#define BOARD_ALLOC allocate
#include <provider.c>

static struct Item *reference(struct Board *parent, int64_t width, const char *text) {
    if (!parent || !text || (const void *)parent == (const void *)text ||
        width < SHRT_MIN || width > SHRT_MAX || strlen(text) > 8) return NULL;
    struct Item *item = createItem();
    if (!item) return NULL;
    if (!setWidth(item, (short)width) || !copyText(item, text, (int)strlen(text)) ||
        !adopt(parent, item)) {
        releaseItem(item);
        return NULL;
    }
    if (!seal(item)) {
        detach(parent, item);
        return NULL;
    }
    return item;
}

static int trial(int generated, int fail, int fault) {
    at = fault;
    count = 0;
    boardFail(fail);
    struct Board *parent = boardOpen();
    if (parent) {
        char label[] = "abcd";
        struct Item *item = generated ? stagedItem(parent, 42, label) : reference(parent, 42, label);
        label[0] = 'X';
        assert((item != NULL) == (!fail && !fault));
        assert(parent->item == item);
        if (item) {
            assert(item->published && item->width == 42 && !strcmp(item->label, "abcd"));
            assert(boardLive() == 3);
        } else assert(boardLive() == 1);
        boardClose(parent);
    } else assert(fault == 1);
    assert(!boardLive() && allocations == releases);
    return boardTrace();
}

int main(void) {
    for (int fail = 0; fail <= 5; ++fail) {
        int expected = trial(0, fail, 0);
        assert(expected == trial(1, fail, 0));
        printf("%d ", expected);
    }
    for (persistent = 0; persistent <= 1; ++persistent) {
        for (int i = 1; i <= 3; ++i) {
            int expected = trial(0, 0, i);
            assert(expected == trial(1, 0, i));
        }
    }
    at = 0;
    boardFail(0);
    struct Board *board = boardOpen();
    assert(!stagedItem(NULL, 42, "abcd") && !stagedItem(board, 42, NULL));
    assert(!stagedItem(board, 42, (const char *)board));
    assert(!stagedItem(board, INT64_MAX, "abcd") && !stagedItem(board, INT64_MIN, "abcd"));
    assert(!stagedItem(board, 1, "123456789") && !boardTrace());
    assert(stagedItem(board, SHRT_MIN, "12345678"));
    boardClose(board);
    assert(!boardLive() && allocations == releases);
    printf("%u %u\n", allocations, releases);
    return 0;
}
