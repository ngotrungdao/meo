#include "structexports.h"
#include <stdint.h>
#include <string.h>

int main(void) {
    meo_context *a = NULL, *b = NULL;
    meo_p13_structexports_array_string first = {0}, second = {0}, stale;
    meo_p13_structexports_array_int32 wrong = {0};
    unsigned char bytes[] = {0x61, 0, 0xc3, 0xa9};
    meo_string_view input[] = {{bytes, sizeof bytes}, {NULL, 0}};
    int64_t result = -1;
    meo_bool null_value = 0;
    if (meo_p13_structexports_abi_version() != UINT32_C(0x00020002) ||
        meo_p13_structexports_context_create(&a) ||
        meo_p13_structexports_context_create(&b)) return 1;
    if (meo_p13_structexports_string_roundtrip(a, input, 2, &first, &second, &result) ||
        result != 2 || first.length != 2 || second.length != 2 ||
        first.element_size != sizeof(meo_string_view) ||
        first.data[0].length != sizeof bytes || memcmp(first.data[0].data, bytes, sizeof bytes) ||
        first.data[1].length || first.data[1].data) return 2;
    memset(bytes, 0, sizeof bytes);
    if (first.data[0].data[0] != 0x61 || second.data[0].data[2] != 0xc3) return 3;
    stale = first;
    memcpy(&wrong, &first, sizeof wrong);
    stale.length++;
    if (meo_p13_structexports_array_release_string(a, &stale) != MEO_INVALID_ARGUMENT ||
        stale.length != first.length + 1) return 9;
    stale = first;
    if (meo_p13_structexports_array_release_string(b, &first) != MEO_INVALID_ARGUMENT ||
        meo_p13_structexports_array_release_int32(a, &wrong) != MEO_INVALID_ARGUMENT ||
        wrong._token != first._token ||
        !first._token || meo_p13_structexports_context_destroy(a) != MEO_BUSY ||
        meo_p13_structexports_array_release_string(a, &first) ||
        meo_p13_structexports_array_release_string(a, &stale) != MEO_INVALID_ARGUMENT ||
        meo_p13_structexports_array_release_string(a, &second)) return 4;
    if (meo_p13_structexports_strings_null(a, NULL, 0, &null_value) || !null_value ||
        meo_p13_structexports_strings_null(a, input, 0, &null_value) || null_value ||
        meo_p13_structexports_string_roundtrip(a, NULL, 0, &first, &second, &result) ||
        first.length || first.data || !first._token || second.length || !second._token ||
        meo_p13_structexports_array_release_string(a, &first) ||
        meo_p13_structexports_array_release_string(a, &second)) return 5;
    bytes[0] = 0xff; input[0].length = 1; result = 123;
    if (meo_p13_structexports_string_roundtrip(a, input, 2, &first, &second, &result) != MEO_INVALID_ARGUMENT ||
        result != 123 || first._token || second._token ||
        meo_p13_structexports_string_failure(a, &first) != MEO_EXCEPTION ||
        first._token) return 6;
    input[0].data = NULL;
    if (meo_p13_structexports_string_roundtrip(a, input, 2, &first, &second, &result) != MEO_INVALID_ARGUMENT ||
        result != 123 || first._token || second._token) return 7;
    input[0].data = bytes; input[0].length = SIZE_MAX;
    if (meo_p13_structexports_string_roundtrip(a, input, 2, &first, &second, &result) != MEO_INVALID_ARGUMENT ||
        result != 123 || first._token || second._token) return 10;
    input[0].data = bytes; input[0].length = 0;
    if (meo_p13_structexports_string_roundtrip(a, input, 2, &first, &second, &result) ||
        meo_p13_structexports_string_fatal(a, &stale) != MEO_INVALID_ARGUMENT) return 8;
    memset(&stale, 0, sizeof stale);
    if (meo_p13_structexports_string_fatal(a, &stale) != MEO_FATAL || stale._token ||
        meo_p13_structexports_array_release_string(a, &first) ||
        meo_p13_structexports_array_release_string(a, &second) ||
        meo_p13_structexports_context_destroy(a) ||
        meo_p13_structexports_context_destroy(b)) return 6;
    return 0;
}
