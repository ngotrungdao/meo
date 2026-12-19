#include "structexports.h"
#include <stdint.h>
#include <string.h>

int main(void) {
    vo4_context *a = NULL, *b = NULL;
    vo4_p13_structexports_array_string first = {0}, second = {0}, stale;
    vo4_p13_structexports_array_int32 wrong = {0};
    unsigned char bytes[] = {0x61, 0, 0xc3, 0xa9};
    vo4_string_view input[] = {{bytes, sizeof bytes}, {NULL, 0}};
    int64_t result = -1;
    vo4_bool null_value = 0;
    if (vo4_p13_structexports_abi_version() != UINT32_C(0x00020002) ||
        vo4_p13_structexports_context_create(&a) ||
        vo4_p13_structexports_context_create(&b)) return 1;
    if (vo4_p13_structexports_string_roundtrip(a, input, 2, &first, &second, &result) ||
        result != 2 || first.length != 2 || second.length != 2 ||
        first.element_size != sizeof(vo4_string_view) ||
        first.data[0].length != sizeof bytes || memcmp(first.data[0].data, bytes, sizeof bytes) ||
        first.data[1].length || first.data[1].data) return 2;
    memset(bytes, 0, sizeof bytes);
    if (first.data[0].data[0] != 0x61 || second.data[0].data[2] != 0xc3) return 3;
    stale = first;
    memcpy(&wrong, &first, sizeof wrong);
    stale.length++;
    if (vo4_p13_structexports_array_release_string(a, &stale) != VO4_INVALID_ARGUMENT ||
        stale.length != first.length + 1) return 9;
    stale = first;
    if (vo4_p13_structexports_array_release_string(b, &first) != VO4_INVALID_ARGUMENT ||
        vo4_p13_structexports_array_release_int32(a, &wrong) != VO4_INVALID_ARGUMENT ||
        wrong._token != first._token ||
        !first._token || vo4_p13_structexports_context_destroy(a) != VO4_BUSY ||
        vo4_p13_structexports_array_release_string(a, &first) ||
        vo4_p13_structexports_array_release_string(a, &stale) != VO4_INVALID_ARGUMENT ||
        vo4_p13_structexports_array_release_string(a, &second)) return 4;
    if (vo4_p13_structexports_strings_null(a, NULL, 0, &null_value) || !null_value ||
        vo4_p13_structexports_strings_null(a, input, 0, &null_value) || null_value ||
        vo4_p13_structexports_string_roundtrip(a, NULL, 0, &first, &second, &result) ||
        first.length || first.data || !first._token || second.length || !second._token ||
        vo4_p13_structexports_array_release_string(a, &first) ||
        vo4_p13_structexports_array_release_string(a, &second)) return 5;
    bytes[0] = 0xff; input[0].length = 1; result = 123;
    if (vo4_p13_structexports_string_roundtrip(a, input, 2, &first, &second, &result) != VO4_INVALID_ARGUMENT ||
        result != 123 || first._token || second._token ||
        vo4_p13_structexports_string_failure(a, &first) != VO4_EXCEPTION ||
        first._token) return 6;
    input[0].data = NULL;
    if (vo4_p13_structexports_string_roundtrip(a, input, 2, &first, &second, &result) != VO4_INVALID_ARGUMENT ||
        result != 123 || first._token || second._token) return 7;
    input[0].data = bytes; input[0].length = SIZE_MAX;
    if (vo4_p13_structexports_string_roundtrip(a, input, 2, &first, &second, &result) != VO4_INVALID_ARGUMENT ||
        result != 123 || first._token || second._token) return 10;
    input[0].data = bytes; input[0].length = 0;
    if (vo4_p13_structexports_string_roundtrip(a, input, 2, &first, &second, &result) ||
        vo4_p13_structexports_string_fatal(a, &stale) != VO4_INVALID_ARGUMENT) return 8;
    memset(&stale, 0, sizeof stale);
    if (vo4_p13_structexports_string_fatal(a, &stale) != VO4_FATAL || stale._token ||
        vo4_p13_structexports_array_release_string(a, &first) ||
        vo4_p13_structexports_array_release_string(a, &second) ||
        vo4_p13_structexports_context_destroy(a) ||
        vo4_p13_structexports_context_destroy(b)) return 6;
    return 0;
}
