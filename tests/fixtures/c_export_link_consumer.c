#ifndef VO4_TEST_HEADER
#define VO4_TEST_HEADER "generated.h"
#endif
#include VO4_TEST_HEADER
#include <stdint.h>
#include <string.h>

int main(void) {
    vo4_context *context = 0;
    int64_t value = 0;
    uint8_t flag = 0;
    vo4_buffer text = {0};
    vo4_buffer bytes = {0}, second_bytes = {0};
    vo4_error error = {0};
    char message[1024] = "untouched";
    size_t required = 0;
    const unsigned char embedded[] = {'a', 0, 'b'};
    const unsigned char unicode[] = {0xf0, 0x9f, 0x8c, 0x8d};
    uint32_t version = vo4_p7_exports_abi_version();
    if (!vo4_abi_compatible(version, vo4_p7_exports_ABI_VERSION) ||
        !vo4_abi_compatible(UINT32_C(0x00010002), UINT32_C(0x00010001)) ||
        vo4_abi_compatible(UINT32_C(0x00010000), UINT32_C(0x00010001)) ||
        vo4_abi_compatible(UINT32_C(0x00020000), UINT32_C(0x00010000)))
        return 2;
    if (vo4_p7_exports_context_create(&context) != VO4_OK ||
        vo4_p7_exports_add(context, 19, 23, &value) != VO4_OK || value != 42 ||
        vo4_p7_exports_invert(context, 0, &flag) != VO4_OK || flag != 1 ||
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
