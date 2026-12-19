#ifndef VO4_TEST_HEADER
#define VO4_TEST_HEADER "generated.h"
#endif
#include VO4_TEST_HEADER
#include <stdint.h>
#include <string.h>

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(_Generic(&vo4_p7_exports_invert,
                        vo4_status (*)(vo4_context *, _Bool, _Bool *): 1,
                        default: 0),
               "bool export must use _Bool parameter and result pointer");
_Static_assert(_Generic(&vo4_p7_exports_echo_char4,
                        vo4_status (*)(vo4_context *, uint32_t, uint32_t *): 1,
                        default: 0),
               "char4 export must use uint32_t parameter/result ABI types");
_Static_assert(_Generic(&vo4_p7_exports_char4_calls,
                        vo4_status (*)(vo4_context *, int64_t *): 1,
                        default: 0),
               "char4 call counter must use the declared status ABI");
#endif

#define CHECK_INTEGER(name, type, low, high) do { \
    type result = 0; \
    if (vo4_p7_exports_echo_##name(context, low, &result) != VO4_OK || result != (low) || \
        vo4_p7_exports_echo_##name(context, high, &result) != VO4_OK || result != (high) || \
        vo4_p7_exports_echo_##name(context, high, NULL) != VO4_INVALID_ARGUMENT) return 3; \
} while (0)

int main(void) {
    vo4_context *context = 0;
    int64_t value = 0;
    vo4_bool flag = 0;
    vo4_buffer text = {0};
    vo4_buffer bytes = {0}, second_bytes = {0};
    union { vo4_buffer align; unsigned char storage[2 * sizeof(vo4_buffer)]; } overlap = {0};
    vo4_error error = {0};
    char message[1024] = "untouched";
    size_t required = 0;
    const unsigned char embedded[] = {'a', 0, 'b'};
    const unsigned char unicode[] = {0xf0, 0x9f, 0x8c, 0x8d};
    uint32_t version = vo4_p7_exports_abi_version();
    if (version != UINT32_C(0x00020001) ||
        vo4_p7_exports_ABI_VERSION != UINT32_C(0x00020001) ||
        !vo4_abi_compatible(version, vo4_p7_exports_ABI_VERSION) ||
        !vo4_abi_compatible(UINT32_C(0x00020002), UINT32_C(0x00020001)) ||
        vo4_abi_compatible(UINT32_C(0x00020000), UINT32_C(0x00020001)) ||
        !vo4_abi_compatible(UINT32_C(0x00010002), UINT32_C(0x00010001)) ||
        vo4_abi_compatible(UINT32_C(0x00010000), UINT32_C(0x00010001)) ||
        vo4_abi_compatible(version, UINT32_C(0x00010000)) ||
        vo4_abi_compatible(UINT32_C(0x00010000), vo4_p7_exports_ABI_VERSION))
        return 2;
    if (vo4_p7_exports_context_create(&context) != VO4_OK) return 1;
    {
        static const uint32_t valid[] = {
            UINT32_C(0), UINT32_C(0x41), UINT32_C(0x20ac),
            UINT32_C(0x1f600), UINT32_C(0x10ffff)
        };
        uint32_t scalar = UINT32_MAX;
        int64_t calls_before = -1, calls_after = -1;
        vo4_error saved_error = {0}, current_error = {0};
        for (size_t i = 0; i < sizeof(valid) / sizeof(valid[0]); ++i)
            if (vo4_p7_exports_echo_char4(context, valid[i], &scalar) != VO4_OK ||
                scalar != valid[i]) return 4;
        if (vo4_p7_exports_echo_char4(context, 0, NULL) != VO4_INVALID_ARGUMENT ||
            vo4_p7_exports_char4_calls(context, &calls_before) != VO4_OK) return 5;
        if (vo4_p7_exports_throw_error(context, &value) != VO4_EXCEPTION ||
            vo4_p7_exports_last_error(context, &saved_error) != VO4_OK ||
            !saved_error.name || strcmp(saved_error.name, "Failure") ||
            !saved_error.path || saved_error.line <= 0) return 6;
        for (uint32_t invalid = UINT32_C(0xd800); invalid <= UINT32_C(0xdfff); ++invalid) {
            scalar = UINT32_C(0x12345678);
            if (vo4_p7_exports_echo_char4(context, invalid, &scalar) != VO4_INVALID_ARGUMENT ||
                scalar != UINT32_C(0x12345678))
                return 6;
        }
        scalar = UINT32_C(0x12345678);
        if (vo4_p7_exports_echo_char4(context, UINT32_C(0x110000), &scalar) != VO4_INVALID_ARGUMENT ||
            scalar != UINT32_C(0x12345678) ||
            vo4_p7_exports_echo_char4(context, UINT32_MAX, &scalar) != VO4_INVALID_ARGUMENT ||
            scalar != UINT32_C(0x12345678) ||
            vo4_p7_exports_last_error(context, &current_error) != VO4_OK ||
            !current_error.name || strcmp(current_error.name, saved_error.name) ||
            !current_error.path || strcmp(current_error.path, saved_error.path) ||
            current_error.line != saved_error.line ||
            vo4_p7_exports_char4_calls(context, &calls_after) != VO4_OK ||
            calls_before != (int64_t)(sizeof(valid) / sizeof(valid[0])) ||
            calls_after != calls_before) return 7;
        if (vo4_p7_exports_last_error(context, &current_error) != VO4_OK || current_error.name ||
            vo4_p7_exports_echo_char4(context, UINT32_C(0x41), &scalar) != VO4_OK ||
            scalar != UINT32_C(0x41) ||
            vo4_p7_exports_char4_calls(context, &calls_after) != VO4_OK ||
            calls_after != calls_before + 1) return 8;
    }
    CHECK_INTEGER(i8, int8_t, INT8_MIN, INT8_MAX);
    CHECK_INTEGER(i16, int16_t, INT16_MIN, INT16_MAX);
    CHECK_INTEGER(i32, int32_t, INT32_MIN, INT32_MAX);
    CHECK_INTEGER(i64, int64_t, INT64_MIN, INT64_MAX);
    CHECK_INTEGER(u8, uint8_t, 0, UINT8_MAX);
    CHECK_INTEGER(u16, uint16_t, 0, UINT16_MAX);
    CHECK_INTEGER(u32, uint32_t, 0, UINT32_MAX);
    CHECK_INTEGER(u64, uint64_t, 0, UINT64_MAX);
    if (vo4_p7_exports_context_destroy(context) != VO4_OK) return 1;
    context = 0;
    if (vo4_p7_exports_context_create(&context) != VO4_OK ||
        vo4_p7_exports_add(context, 19, 23, &value) != VO4_OK || value != 42 ||
        vo4_p7_exports_invert(context, 0, &flag) != VO4_OK || flag != 1 ||
        vo4_p7_exports_invert(context, 2, &flag) != VO4_OK || flag != 0 ||
        vo4_p7_exports_invert(context, 0, NULL) != VO4_INVALID_ARGUMENT ||
        vo4_p7_exports_invert(NULL, 0, &flag) != VO4_INVALID_ARGUMENT || flag != 0 ||
        vo4_p7_exports_greet(context, (const unsigned char *)"Vo4", 3, &text) != VO4_OK ||
        text.length != 11 || memcmp(text.data, "Hello, Vo4!", 11) ||
        vo4_p7_exports_buffer_release(&text) != VO4_OK || text.data || text.length ||
        vo4_p7_exports_echo(context, NULL, 0, &text) != VO4_OK || text.length ||
        vo4_p7_exports_buffer_release(&text) != VO4_OK ||
        vo4_p7_exports_echo(context, embedded, sizeof(embedded), &text) != VO4_OK ||
        text.length != sizeof(embedded) || memcmp(text.data, embedded, sizeof(embedded)) ||
        vo4_p7_exports_buffer_release(&text) != VO4_OK ||
        vo4_p7_exports_echo(context, unicode, sizeof(unicode), &text) != VO4_OK ||
        text.length != sizeof(unicode) || memcmp(text.data, unicode, sizeof(unicode)) ||
        vo4_p7_exports_buffer_release(&text) != VO4_OK ||
        vo4_p7_exports_echo(context, (const unsigned char *)"\xff", 1, &text) != VO4_INVALID_ARGUMENT ||
        vo4_p7_exports_transform(context, embedded, SIZE_MAX, &bytes, &value) != VO4_INVALID_ARGUMENT ||
        vo4_p7_exports_transform(context, embedded, sizeof(embedded), &bytes, &value) != VO4_OK ||
        value != 4 || bytes.length != 4 || bytes.data[0] != 255 || bytes.data[1] != 0 ||
        bytes.data[2] != 'b' || bytes.data[3] != 128 ||
        vo4_p7_exports_buffer_release(&bytes) != VO4_OK ||
        vo4_p7_exports_transform(context, NULL, 0, &bytes, (int64_t *)&bytes.length) != VO4_INVALID_ARGUMENT ||
        bytes.data || bytes.length ||
        vo4_p7_exports_two_buffers(context, NULL, 0, (vo4_buffer *)(void *)overlap.storage,
            NULL, 0, (vo4_buffer *)(void *)(overlap.storage + offsetof(vo4_buffer, length))) != VO4_INVALID_ARGUMENT ||
        vo4_p7_exports_two_buffers(context, NULL, 0,
            (vo4_buffer *)(void *)(overlap.storage + offsetof(vo4_buffer, length)),
            NULL, 0, (vo4_buffer *)(void *)overlap.storage) != VO4_INVALID_ARGUMENT ||
        vo4_p7_exports_two_buffers(context, NULL, 0, &bytes, NULL, 0, &bytes) != VO4_INVALID_ARGUMENT ||
        vo4_p7_exports_two_buffers(context, NULL, 0, &bytes, NULL, 0, &second_bytes) != VO4_OK ||
        bytes.length != 1 || bytes.data[0] != 1 || second_bytes.length != 1 || second_bytes.data[0] != 2 ||
        vo4_p7_exports_buffer_release(&bytes) != VO4_OK ||
        vo4_p7_exports_buffer_release(&second_bytes) != VO4_OK ||
        vo4_p7_exports_fail_buffer(context, embedded, sizeof(embedded), &bytes) != VO4_EXCEPTION ||
        bytes.data || bytes.length ||
        vo4_p7_exports_call_transform(context, &value) != VO4_OK || value != 2 ||
        vo4_p7_exports_label_buffer(context, NULL, 0, &bytes, &bytes) != VO4_INVALID_ARGUMENT ||
        vo4_p7_exports_label_buffer(context, NULL, 0, &bytes, &text) != VO4_OK ||
        bytes.length != 1 || bytes.data[0] != 9 || text.length != 6 || memcmp(text.data, "buffer", 6) ||
        vo4_p7_exports_buffer_release(&bytes) != VO4_OK ||
        vo4_p7_exports_buffer_release(&text) != VO4_OK ||
        vo4_p7_exports_fail_text(context, (const unsigned char *)"test", 4, &text) != VO4_EXCEPTION ||
        vo4_p7_exports_last_error(context, &error) != VO4_OK ||
        !error.name || strcmp(error.name, "Failure") ||
        vo4_p7_exports_last_error_message(context, message, 2, &required) != VO4_BUFFER_TOO_SMALL ||
        strcmp(message, "untouched") || required <= 2 || required > sizeof(message) ||
        vo4_p7_exports_last_error_message(context, message, sizeof(message), &required) != VO4_OK ||
        strncmp(message, "Failure at ", 11) || strlen(message) + 1 != required ||
        vo4_p7_exports_throw_error(context, &value) != VO4_EXCEPTION ||
        vo4_p7_exports_last_error(context, &error) != VO4_OK ||
        !error.name || strcmp(error.name, "Failure") || !error.path || error.line <= 0 ||
        vo4_p7_exports_clear(context) != VO4_OK ||
        vo4_p7_exports_last_error(context, &error) != VO4_OK || error.name ||
        vo4_p7_exports_last_error_message(context, message, sizeof(message), &required) != VO4_OK ||
        message[0] || required != 1 ||
        vo4_p7_exports_context_destroy(context) != VO4_OK)
        return 1;
    return 0;
}
