/* Separate test executable. Never part of the published client or package. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int live[10], stops, fault, allocation, blocks, persistent;
static int input, window, widgets, converted, painted, reset;
static int frames, consumed, cancelled, opened, closed;

static void *allocate(size_t bytes) {
    if (++allocation == fault || (persistent && fault && allocation > fault)) return NULL;
    void *ptr = calloc(1, bytes);
    if (ptr) ++blocks;
    return ptr;
}
static void release(void *ptr) {
    assert(ptr && blocks > 0);
    --blocks;
    free(ptr);
}

static int acquired(int stage) {
    assert(!live[stage]);
    live[stage] = 1;
    if (stage == 1) ++opened;
    return stage != stops;
}
static void dropped(int stage) {
    assert(live[stage]);
    if (stage == 1) ++closed;
    if (stage == 2) assert(!live[3]);
    if (stage == 1 || stage == 3) assert(!live[5] && !live[7] && !live[9]);
    if (stage == 4 || stage == 6 || stage == 8) assert(!live[stage + 1]);
    live[stage] = 0;
}

static void step(const char *op) {
    if (!strcmp(op, "startInput")) {
        assert(!input && !window && !converted && !reset);
        input = 1;
    } else if (!strcmp(op, "endInput")) {
        assert(input);
        input = 0;
    } else if (!strcmp(op, "beginWindow")) {
        assert(!input && !window);
        window = 1;
        widgets = 0;
    } else if (!strcmp(op, "increment") || !strcmp(op, "edit")) {
        assert(window);
        ++widgets;
    } else if (!strcmp(op, "endWindow")) {
        assert(window);
        window = 0;
    } else if (!strcmp(op, "convert")) {
        assert(!window && widgets == 2 && !converted);
        converted = 1;
    } else if (!strcmp(op, "consumed")) {
        assert(converted && !painted && !reset);
        painted = 1;
        ++consumed;
    } else if (!strcmp(op, "resetBuffers")) {
        assert(!window && !reset && converted == painted);
        if (!converted) {
            assert(!widgets);
            ++cancelled;
        }
        reset = 1;
    } else if (!strcmp(op, "clearFrame")) {
        assert(reset);
        ++frames;
        converted = painted = reset = 0;
    }
}

#define PANEL_STEP(name) step(#name)
#define ACQUIRED(stage) acquired(stage)
#define DROPPED(stage) dropped(stage)
#define PANEL_MALLOC(n) allocate(n)
#define PANEL_CALLOC(n, size) allocate((n)*(size))
#define PANEL_FREE(ptr) release(ptr)
#include <provider.c>

static void balanced(void) {
    for (int i = 1; i <= 9; ++i) assert(!live[i]);
    assert(!blocks && opened == closed && !input && !window && !converted && !painted && !reset);
    assert(frames == consumed + cancelled);
}

static void finish(void) {
    balanced();
    fprintf(stderr, "panels=%d closed=%d draws=%d discarded=%d live=%d\n",
            opened, closed, consumed, cancelled, blocks);
}

int panel_main(int, char **);
int main(int argc, char **argv) {
    for (stops = 1; stops <= 9; ++stops) {
        assert(panelOpen() == NULL);
        balanced();
    }
    stops = 0;
    for (persistent = 0; persistent <= 1; ++persistent) {
        for (fault = 1; fault <= 5; ++fault) {
            allocation = 0;
            assert(panelOpen() == NULL && allocation == fault);
            balanced();
        }
    }
    fault = 0;
    struct Panel *p = panelOpen();
    assert(p);
    p->length = -1;
    assert(panelLength(p) == -1 && panelByte(p, 0) == -1);
    p->length = 16;
    assert(panelLength(p) == -1);
    p->length = 1;
    p->text[0] = (char)0xc3;
    assert(panelLength(p) == -1 && panelByte(p, 0) == -1);
    p->text[1] = (char)0xa9;
    p->length = 2;
    assert(panelLength(p) == 2 && panelByte(p, 1) == 169 && panelByte(p, 2) == -1);
    panelClose(p);
    balanced();
    opened = closed = 0;
    assert(!atexit(finish));
    return panel_main(argc, argv);
}
