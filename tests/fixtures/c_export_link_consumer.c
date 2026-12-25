#ifndef MEO_TEST_HEADER
#define MEO_TEST_HEADER "generated.h"
#endif
#include MEO_TEST_HEADER
#include <stdint.h>
#include <string.h>

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(_Generic(&meo_p7_exports_invert,
                        meo_status (*)(meo_context *, _Bool, _Bool *): 1,
                        default: 0),
               "bool export must use _Bool parameter and result pointer");
_Static_assert(_Generic(&meo_p7_exports_echo_char4,
                        meo_status (*)(meo_context *, uint32_t, uint32_t *): 1,
                        default: 0),
               "char4 export must use uint32_t parameter/result ABI types");
_Static_assert(_Generic(&meo_p7_exports_char4_calls,
                        meo_status (*)(meo_context *, int64_t *): 1,
                        default: 0),
               "char4 call counter must use the declared status ABI");
#endif

#define CHECK_INTEGER(name, type, low, high) do { \
    type result = 0; \
    if (meo_p7_exports_echo_##name(context, low, &result) != MEO_OK || result != (low) || \
        meo_p7_exports_echo_##name(context, high, &result) != MEO_OK || result != (high) || \
        meo_p7_exports_echo_##name(context, high, NULL) != MEO_INVALID_ARGUMENT) return 3; \
} while (0)

int main(void) {
    meo_context *context = 0;
    int64_t value = 0;
    meo_bool flag = 0;
    meo_buffer text = {0};
    meo_buffer bytes = {0}, second_bytes = {0};
    union { meo_buffer align; unsigned char storage[2 * sizeof(meo_buffer)]; } overlap = {0};
    meo_error error = {0};
    char message[1024] = "untouched";
    size_t required = 0;
    const unsigned char embedded[] = {'a', 0, 'b'};
    const unsigned char unicode[] = {0xf0, 0x9f, 0x8c, 0x8d};
    uint32_t version = meo_p7_exports_abi_version();
    if (version != UINT32_C(0x00020001) ||
        meo_p7_exports_ABI_VERSION != UINT32_C(0x00020001) ||
        !meo_abi_compatible(version, meo_p7_exports_ABI_VERSION) ||
        !meo_abi_compatible(UINT32_C(0x00020002), UINT32_C(0x00020001)) ||
        meo_abi_compatible(UINT32_C(0x00020000), UINT32_C(0x00020001)) ||
        !meo_abi_compatible(UINT32_C(0x00010002), UINT32_C(0x00010001)) ||
        meo_abi_compatible(UINT32_C(0x00010000), UINT32_C(0x00010001)) ||
        meo_abi_compatible(version, UINT32_C(0x00010000)) ||
        meo_abi_compatible(UINT32_C(0x00010000), meo_p7_exports_ABI_VERSION))
        return 2;
    if (meo_p7_exports_context_create(&context) != MEO_OK) return 1;
    {
        static const uint32_t valid[] = {
            UINT32_C(0), UINT32_C(0x41), UINT32_C(0x20ac),
            UINT32_C(0x1f600), UINT32_C(0x10ffff)
        };
        uint32_t scalar = UINT32_MAX;
        int64_t calls_before = -1, calls_after = -1;
        meo_error saved_error = {0}, current_error = {0};
        for (size_t i = 0; i < sizeof(valid) / sizeof(valid[0]); ++i)
            if (meo_p7_exports_echo_char4(context, valid[i], &scalar) != MEO_OK ||
                scalar != valid[i]) return 4;
        if (meo_p7_exports_echo_char4(context, 0, NULL) != MEO_INVALID_ARGUMENT ||
            meo_p7_exports_char4_calls(context, &calls_before) != MEO_OK) return 5;
        if (meo_p7_exports_throw_error(context, &value) != MEO_EXCEPTION ||
            meo_p7_exports_last_error(context, &saved_error) != MEO_OK ||
            !saved_error.name || strcmp(saved_error.name, "Failure") ||
            !saved_error.path || saved_error.line <= 0) return 6;
        for (uint32_t invalid = UINT32_C(0xd800); invalid <= UINT32_C(0xdfff); ++invalid) {
            scalar = UINT32_C(0x12345678);
            if (meo_p7_exports_echo_char4(context, invalid, &scalar) != MEO_INVALID_ARGUMENT ||
                scalar != UINT32_C(0x12345678))
                return 6;
        }
        scalar = UINT32_C(0x12345678);
        if (meo_p7_exports_echo_char4(context, UINT32_C(0x110000), &scalar) != MEO_INVALID_ARGUMENT ||
            scalar != UINT32_C(0x12345678) ||
            meo_p7_exports_echo_char4(context, UINT32_MAX, &scalar) != MEO_INVALID_ARGUMENT ||
            scalar != UINT32_C(0x12345678) ||
            meo_p7_exports_last_error(context, &current_error) != MEO_OK ||
            !current_error.name || strcmp(current_error.name, saved_error.name) ||
            !current_error.path || strcmp(current_error.path, saved_error.path) ||
            current_error.line != saved_error.line ||
            meo_p7_exports_char4_calls(context, &calls_after) != MEO_OK ||
            calls_before != (int64_t)(sizeof(valid) / sizeof(valid[0])) ||
            calls_after != calls_before) return 7;
        if (meo_p7_exports_last_error(context, &current_error) != MEO_OK || current_error.name ||
            meo_p7_exports_echo_char4(context, UINT32_C(0x41), &scalar) != MEO_OK ||
            scalar != UINT32_C(0x41) ||
            meo_p7_exports_char4_calls(context, &calls_after) != MEO_OK ||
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
    if (meo_p7_exports_context_destroy(context) != MEO_OK) return 1;
    context = 0;
    if (meo_p7_exports_context_create(&context) != MEO_OK ||
        meo_p7_exports_add(context, 19, 23, &value) != MEO_OK || value != 42 ||
        meo_p7_exports_invert(context, 0, &flag) != MEO_OK || flag != 1 ||
        meo_p7_exports_invert(context, 2, &flag) != MEO_OK || flag != 0 ||
        meo_p7_exports_invert(context, 0, NULL) != MEO_INVALID_ARGUMENT ||
        meo_p7_exports_invert(NULL, 0, &flag) != MEO_INVALID_ARGUMENT || flag != 0 ||
        meo_p7_exports_greet(context, (const unsigned char *)"Meo", 3, &text) != MEO_OK ||
        text.length != 11 || memcmp(text.data, "Hello, Meo!", 11) ||
        meo_p7_exports_buffer_release(&text) != MEO_OK || text.data || text.length ||
        meo_p7_exports_echo(context, NULL, 0, &text) != MEO_OK || text.length ||
        meo_p7_exports_buffer_release(&text) != MEO_OK ||
        meo_p7_exports_echo(context, embedded, sizeof(embedded), &text) != MEO_OK ||
        text.length != sizeof(embedded) || memcmp(text.data, embedded, sizeof(embedded)) ||
        meo_p7_exports_buffer_release(&text) != MEO_OK ||
        meo_p7_exports_echo(context, unicode, sizeof(unicode), &text) != MEO_OK ||
        text.length != sizeof(unicode) || memcmp(text.data, unicode, sizeof(unicode)) ||
        meo_p7_exports_buffer_release(&text) != MEO_OK ||
        meo_p7_exports_echo(context, (const unsigned char *)"\xff", 1, &text) != MEO_INVALID_ARGUMENT ||
        meo_p7_exports_transform(context, embedded, SIZE_MAX, &bytes, &value) != MEO_INVALID_ARGUMENT ||
        meo_p7_exports_transform(context, embedded, sizeof(embedded), &bytes, &value) != MEO_OK ||
        value != 4 || bytes.length != 4 || bytes.data[0] != 255 || bytes.data[1] != 0 ||
        bytes.data[2] != 'b' || bytes.data[3] != 128 ||
        meo_p7_exports_buffer_release(&bytes) != MEO_OK ||
        meo_p7_exports_transform(context, NULL, 0, &bytes, (int64_t *)&bytes.length) != MEO_INVALID_ARGUMENT ||
        bytes.data || bytes.length ||
        meo_p7_exports_two_buffers(context, NULL, 0, (meo_buffer *)(void *)overlap.storage,
            NULL, 0, (meo_buffer *)(void *)(overlap.storage + offsetof(meo_buffer, length))) != MEO_INVALID_ARGUMENT ||
        meo_p7_exports_two_buffers(context, NULL, 0,
            (meo_buffer *)(void *)(overlap.storage + offsetof(meo_buffer, length)),
            NULL, 0, (meo_buffer *)(void *)overlap.storage) != MEO_INVALID_ARGUMENT ||
        meo_p7_exports_two_buffers(context, NULL, 0, &bytes, NULL, 0, &bytes) != MEO_INVALID_ARGUMENT ||
        meo_p7_exports_two_buffers(context, NULL, 0, &bytes, NULL, 0, &second_bytes) != MEO_OK ||
        bytes.length != 1 || bytes.data[0] != 1 || second_bytes.length != 1 || second_bytes.data[0] != 2 ||
        meo_p7_exports_buffer_release(&bytes) != MEO_OK ||
        meo_p7_exports_buffer_release(&second_bytes) != MEO_OK ||
        meo_p7_exports_fail_buffer(context, embedded, sizeof(embedded), &bytes) != MEO_EXCEPTION ||
        bytes.data || bytes.length ||
        meo_p7_exports_call_transform(context, &value) != MEO_OK || value != 2 ||
        meo_p7_exports_label_buffer(context, NULL, 0, &bytes, &bytes) != MEO_INVALID_ARGUMENT ||
        meo_p7_exports_label_buffer(context, NULL, 0, &bytes, &text) != MEO_OK ||
        bytes.length != 1 || bytes.data[0] != 9 || text.length != 6 || memcmp(text.data, "buffer", 6) ||
        meo_p7_exports_buffer_release(&bytes) != MEO_OK ||
        meo_p7_exports_buffer_release(&text) != MEO_OK ||
        meo_p7_exports_fail_text(context, (const unsigned char *)"test", 4, &text) != MEO_EXCEPTION ||
        meo_p7_exports_last_error(context, &error) != MEO_OK ||
        !error.name || strcmp(error.name, "Failure") ||
        meo_p7_exports_last_error_message(context, message, 2, &required) != MEO_BUFFER_TOO_SMALL ||
        strcmp(message, "untouched") || required <= 2 || required > sizeof(message) ||
        meo_p7_exports_last_error_message(context, message, sizeof(message), &required) != MEO_OK ||
        strncmp(message, "Failure at ", 11) || strlen(message) + 1 != required ||
        meo_p7_exports_throw_error(context, &value) != MEO_EXCEPTION ||
        meo_p7_exports_last_error(context, &error) != MEO_OK ||
        !error.name || strcmp(error.name, "Failure") || !error.path || error.line <= 0 ||
        meo_p7_exports_clear(context) != MEO_OK ||
        meo_p7_exports_last_error(context, &error) != MEO_OK || error.name ||
        meo_p7_exports_last_error_message(context, message, sizeof(message), &required) != MEO_OK ||
        message[0] || required != 1 ||
        meo_p7_exports_context_destroy(context) != MEO_OK)
        return 1;
    return 0;
}
