#include "c_export_allocation_probe.h"
#include "c_export_values_data.h"

static int sweep(int flat) {
    Pair pair = {keys[0], student};
    School input = {{&student, 1, 1}, {&pair, 1, 1}, {keys, 1, 1}};
    for (size_t failure = 1; failure < 512; ++failure) {
        MeoLibraryContext *ctx = NULL;
        Snapshot snapshot = {0};
        Students list = {0};
        if (meo_p6_values_context_create(&ctx)) return 1;
        attempts = failed_at = 0;
        fail_at = failure;
        int status = flat ? meo_p6_values_copyStudents(ctx, &student, 1, &list) :
                            meo_p6_values_snapshot(ctx, &input, &snapshot);
        fail_at = 0;
        if (failed_at) {
            if ((status != MEO_LIBRARY_FAILED && status != MEO_LIBRARY_FATAL) ||
                snapshot.data || snapshot._token || list.data || list.length ||
                list.element_size || list._token) return 2;
        } else if (status || (flat ? release_students(ctx, &list) : release_snapshot(ctx, &snapshot)))
            return 3;
        if (meo_p6_values_context_destroy(ctx) || live) return 4;
        if (!failed_at) {
            printf("PASS %s: %zu injected failures\n", flat ? "students" : "school", failure - 1);
            return 0;
        }
    }
    return 5;
}

int main(void) {
    return sweep(0) || sweep(1);
}
