#include "panel.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if NK_INCLUDE_FIXED_TYPES != 1 || NK_INCLUDE_DEFAULT_ALLOCATOR != 1 || NK_INCLUDE_VERTEX_BUFFER_OUTPUT != 1
#error Inconsistent panel features
#endif
#if defined(NK_IMPLEMENTATION) || defined(NK_INCLUDE_FONT_BAKING) || defined(NK_INCLUDE_DEFAULT_FONT)
#error Unexpected implementation or font provider
#endif
#define NK_IMPLEMENTATION
#include "nuklear.h"

enum { WIDTH = 280, HEIGHT = 150, BLOCK_SIZE = 128 * 1024 };
struct Panel {
    struct nk_context context;
    struct nk_user_font font;
    struct nk_convert_config config;
    struct nk_rect bounds;
    struct nk_buffer buffers[3];
    void *arena, *blocks[3];
    int ready, initialized, length, painted;
    char text[16];
    unsigned char pixels[HEIGHT][WIDTH][3];
};
#ifndef PANEL_STEP
#define PANEL_STEP(name) ((void)0)
#endif
#include "operations.h"
#include "render.h"

/* Test-only accounting can stop after any completed acquisition. */
#ifndef ACQUIRED
#define PANEL_CALLOC calloc
#define PANEL_MALLOC malloc
#define PANEL_FREE free
#define ACQUIRED(stage) 1
#define DROPPED(stage) ((void)0)
#endif

void panelClose(struct Panel *p) {
    if (!p) return;
    while (p->initialized) {
        int i = --p->initialized;
        panel_dispose(p, i);
        DROPPED(5 + i * 2);
    }
    if (p->ready) {
        panel_shutdown(p);
        DROPPED(3);
    }
    for (int i = 2; i >= 0; --i) {
        if (p->blocks[i]) {
            PANEL_FREE(p->blocks[i]);
            DROPPED(4 + i * 2);
        }
    }
    if (p->arena) {
        PANEL_FREE(p->arena);
        DROPPED(2);
    }
    PANEL_FREE(p);
    DROPPED(1);
}

struct Panel *panelOpen(void) {
    struct Panel *p = PANEL_CALLOC(1, sizeof *p);
    if (!p) return NULL;
    if (!ACQUIRED(1)) goto fail;
    setup_renderer(p);
    p->arena = PANEL_MALLOC(BLOCK_SIZE);
    if (!p->arena || !ACQUIRED(2)) goto fail;
    p->ready = panel_init(p);
    if (!p->ready || !ACQUIRED(3)) goto fail;
    for (int i = 0; i < 3; ++i) {
        p->blocks[i] = PANEL_MALLOC(BLOCK_SIZE);
        if (!p->blocks[i] || !ACQUIRED(4 + i * 2)) goto fail;
        panel_setup(p, i);
        ++p->initialized;
        if (!ACQUIRED(5 + i * 2)) goto fail;
    }
    return p;
fail:
    panelClose(p);
    return NULL;
}

/* A fixed edit reopened by the library reserves its final byte. */
int panelLength(struct Panel *p) {
    if (p->length < 0 || p->length >= (int)sizeof p->text) return -1;
    for (int i = 0; i < p->length;) {
        char check[NK_UTF_SIZE];
        nk_rune rune;
        int n = nk_utf_decode(p->text + i, &rune, p->length - i);
        if (n <= 0 || n > p->length - i || nk_utf_encode(rune, check, sizeof check) != n ||
            memcmp(p->text + i, check, (size_t)n)) return -1;
        i += n;
    }
    return p->length;
}

int panelByte(struct Panel *p, int i) {
    return i >= 0 && i < panelLength(p) ? (unsigned char)p->text[i] : -1;
}
