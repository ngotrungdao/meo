#include "c_export_allocation_probe.h"

int main(void) {
    for (size_t failure = 1; failure < 512; ++failure) {
        VoLibraryContext *ctx = NULL;
        if (vo4_p7_outputs_context_create(&ctx)) return 1;
        vo4_p7_outputs_array_map_string_list_set_string groups = {0};
        vo4_p7_outputs_array_set_int64 ids = {0};
        vo4_p7_outputs_array_list_list_string rows = {0};
        int64_t result = 123;
        attempts = failed_at = 0;
        fail_at = failure;
        int status = vo4_p7_outputs_make(ctx, &groups, &ids, &rows, &result);
        fail_at = 0;
        if (failed_at) {
            if ((status != VO4_LIBRARY_FAILED && status != VO4_LIBRARY_FATAL) ||
                result != 123 || groups.data || groups.length || groups.element_size || groups._token ||
                ids.data || ids.length || ids.element_size || ids._token ||
                rows.data || rows.length || rows.element_size || rows._token) return 2;
        } else if (status || result != 37 ||
                   vo4_p7_outputs_array_release_set_int64(ctx, &ids) ||
                   vo4_p7_outputs_array_release_list_list_string(ctx, &rows) ||
                   vo4_p7_outputs_array_release_map_string_list_set_string(ctx, &groups)) return 3;
        if (vo4_p7_outputs_context_destroy(ctx) || live) return 4;
        if (!failed_at) return 0;
    }
    return 5;
}
