#include "c_export_allocation_probe.h"

int main(void) {
    const unsigned char key[] = "key";
    const int64_t ids[] = {1};
    vo4_t626f78_m626f78_s426f78_f655f6d6170_0_pair entries[] = {{{key, 3}, {ids, 1}}};
    vo4_string_view names[] = {{key, 3}};
    vo4_p3_box_struct_Box input = {8, {{key, 3}, 'A'}, {names, 1, 1}, {entries, 1, 1}};
    for (size_t failure = 1; failure < 512; ++failure) {
        VoLibraryContext *ctx = NULL;
        if (vo4_p3_box_context_create(&ctx)) return 1;
        vo4_t626f78_m626f78_s426f78_owned result = {0};
        vo4_p3_box_array_int32 counts = {0};
        attempts = failed_at = 0;
        fail_at = failure;
        int status = vo4_p3_box_update(ctx, &input, &counts, &result);
        fail_at = 0;
        if (failed_at) {
            if ((status != VO4_LIBRARY_FAILED && status != VO4_LIBRARY_FATAL) ||
                result.data || result._token || counts.data || counts._token ||
                counts.length || counts.element_size) return 2;
        } else if (status || !result.data || result.data->v_id != 9 ||
                   vo4_p3_box_struct_release_vo4_t626f78_m626f78_s426f78(ctx, &result) ||
                   vo4_p3_box_array_release_int32(ctx, &counts)) return 3;
        if (vo4_p3_box_context_destroy(ctx) || live) return 4;
        if (!failed_at) {
            printf("PASS managed struct rollback: %zu injected failures\n", failure - 1);
            return 0;
        }
    }
    return 5;
}
