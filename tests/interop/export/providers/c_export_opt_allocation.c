#include "c_export_allocation_probe.h"
#include "c_export_opt_data.h"

static int sweep(int flat) {
    Pair pairs[] = {{names[0], rows[0]}, {names[2], rows[1]}};
    Batch input = {{pairs, 2, 1}, {names, 3, 1}};
    for (size_t n = 1; n < 512; ++n) {
        MeoLibraryContext *ctx = NULL;
        Snapshot snapshot = {0};
        Rows out = {0};
        Names strings = {0};
        if (meo_p3_opt_context_create(&ctx)) return 1;
        attempts = failed_at = 0;
        fail_at = n;
        int status = flat ? meo_p3_opt_duplicateItem(ctx, rows, 2, names, 3, &out, &strings) :
                            meo_p3_opt_snapshot(ctx, &input, &snapshot);
        fail_at = 0;
        if (failed_at) {
            if ((status != MEO_LIBRARY_FAILED && status != MEO_LIBRARY_FATAL) ||
                snapshot.data || snapshot._token || out.data || out.length || out.element_size ||
                out._token || strings.data || strings.length || strings.element_size || strings._token)
                return 2;
        } else if (status || (flat ? (release_rows(ctx, &out) || release_names(ctx, &strings)) :
                                     release_batch(ctx, &snapshot))) return 3;
        if (meo_p3_opt_context_destroy(ctx) || live) return 4;
        if (!failed_at) {
            printf("PASS explicit presence %s: %zu injected failures\n", flat ? "lists" : "batch", n - 1);
            return n == 1;
        }
    }
    return 5;
}

int main(void) {
    return sweep(0) || sweep(1);
}
