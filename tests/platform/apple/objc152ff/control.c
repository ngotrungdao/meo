#include "backend.h"
struct Feed { Notice block; };
static int mc_Feed_c_reply_(int response) { return response; }
static Feed *open_feed(Notice b, int once) {
    Feed *f = calloc(1, sizeof *f);
    if (!f) return NULL;
    COUNT(16);
    f->block = KEEP(b);
    COUNT(9);
    if (!admit(f->block, once)) {
        DROP(f->block); COUNT(10); retire(NULL); free(f); return NULL;
    }
    if (once) { DROP(f->block); COUNT(10); f->block = NULL; }
    return f;
}
static Feed *mc_Feed_c_newOnce_(Notice b) { return open_feed(b, 1); }
static Feed *mc_Feed_c_newFeed_(Notice b) { return open_feed(b, 0); }
static void mc_Feed_invalidate(Feed *f) { (void)f; if (!ENTRY()) abort(); }
static void mc_release(Feed *f) { retire(f->block); free(f); }
