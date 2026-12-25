#include "c_export_allocation_probe.h"

int main(void) {
    for (size_t failure = 1; failure < 512; ++failure) {
        MeoLibraryContext *ctx = NULL;
        if (meo_p7_outputs_context_create(&ctx)) return 1;
        meo_p7_outputs_array_map_string_list_set_string groups = {0};
        meo_p7_outputs_array_set_int64 ids = {0};
        meo_p7_outputs_array_list_list_string rows = {0};
        int64_t result = 123;
        attempts = failed_at = 0;
        fail_at = failure;
        int status = meo_p7_outputs_make(ctx, &groups, &ids, &rows, &result);
        fail_at = 0;
        if (failed_at) {
            if ((status != MEO_LIBRARY_FAILED && status != MEO_LIBRARY_FATAL) ||
                result != 123 || groups.data || groups.length || groups.element_size || groups._token ||
                ids.data || ids.length || ids.element_size || ids._token ||
                rows.data || rows.length || rows.element_size || rows._token) return 2;
        } else if (status || result != 37 ||
                   meo_p7_outputs_array_release_set_int64(ctx, &ids) ||
                   meo_p7_outputs_array_release_list_list_string(ctx, &rows) ||
                   meo_p7_outputs_array_release_map_string_list_set_string(ctx, &groups)) return 3;
        if (meo_p7_outputs_context_destroy(ctx) || live) return 4;
        if (!failed_at) return 0;
    }
    return 5;
}
