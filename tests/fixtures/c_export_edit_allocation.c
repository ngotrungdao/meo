#include "c_export_allocation_probe.h"
#include "c_export_edit_data.h"

int main(void) {
    for (size_t n = 1; n < 512; ++n) {
        VoLibraryContext *ctx = NULL;
        if (vo4_p4_edit_context_create(&ctx)) return 1;
        attempts = failed_at = 0;
        fail_at = n;
        int status = UPDATE(0, &result);
        fail_at = 0;
        if (failed_at) {
            if ((status != VO4_LIBRARY_FAILED && status != VO4_LIBRARY_FATAL) || !unchanged())
                return 2;
        } else if (status || !updated() || vo4_p4_edit_array_release_int32(ctx, &out)) return 3;
        if (vo4_p4_edit_context_destroy(ctx) || live) return 4;
        if (!failed_at) {
            printf("PASS fixed copyback: %zu injected failures\n", n - 1);
            return n == 1;
        }
    }
    return 5;
}
