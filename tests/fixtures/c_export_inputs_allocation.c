#include "c_export_allocation_probe.h"

static int sweep(int duplicate) {
    const unsigned char row[] = "row", red[] = "red";
    MeoLibraryStringView tags[] = {{red, 3}, {red, 3}};
    meo_i6_inputs_0_1_inspect_view sets[] = {{tags, 1}, {tags, 1 + duplicate}};
    meo_i6_inputs_0_0_inspect_pair groups[] = {{{row, 3}, {sets, 2}}};
    int64_t ids[] = {7, 8};
    for (size_t failure = 1; failure < 512; ++failure) {
        MeoLibraryContext *context = NULL;
        if (meo_p6_inputs_context_create(&context)) return 1;
        int64_t result = 123;
        int32_t flag = 5;
        attempts = failed_at = 0;
        fail_at = failure;
        int status = meo_p6_inputs_inspect(context, groups, 1, ids, 2, &flag, 1, &result);
        fail_at = 0;
        if (status && (result != 123 || flag != 5)) return 2;
        if (meo_p6_inputs_context_destroy(context) || live) return 3;
        if (!failed_at) {
            if (duplicate) return status != MEO_LIBRARY_INVALID_ARGUMENT;
            return status || result != 2 || flag != 9;
        }
        if (status != MEO_LIBRARY_FAILED && status != MEO_LIBRARY_FATAL) return 4;
    }
    return 5;
}

int main(void) {
    return sweep(0) || sweep(1);
}
