#include "c_export_allocation_probe.h"

int main(void) {
    static const int32_t first[] = {4, -2};
    static const int32_t last[] = {8};
    meo_p6_nested_list_int32_view input[] = {
        {first, 2}, {NULL, 0}, {last, 1}
    };
    for (size_t failure = 1; failure < 512; ++failure) {
        MeoLibraryContext *context = NULL;
        meo_p6_nested_array_list_int32 result = {0};
        int64_t value = 1234;
        fail_at = 0;
        if (meo_p6_nested_context_create(&context)) return 1;
        attempts = failed_at = 0;
        fail_at = failure;
        int status = meo_p6_nested_roundtrip(context, input, 3, &result, &value);
        size_t used = attempts;
        fail_at = 0;
        if (!status) {
            if (value != 3 || result.length != 3 || !result.data ||
                result.data[0].length != 2 || result.data[0].data[0] != 4 ||
                result.data[0].data[1] != -2 ||
                result.data[1].length || result.data[1].data ||
                result.data[2].length != 1 || result.data[2].data[0] != 8 ||
                meo_p6_nested_array_release_list_int32(context, &result))
                return 2;
        } else if ((status != MEO_LIBRARY_FAILED && status != MEO_LIBRARY_FATAL) ||
                   result.data || result.length || result.element_size || result._token ||
                   value != 1234 || failed_at != failure) {
            return 3;
        }
        if (meo_p6_nested_context_destroy(context) || live) return 4;
        if (!status) {
            if (used >= failure) return 5;
            puts("PASS nested C array allocation-failure sweep");
            return 0;
        }
    }
    return 6;
}
