/* Frozen old-client expectations. Compile against this directory only. */
#include "exports.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
#define ASSERT(c, m) static_assert(c, m)
#else
#define ASSERT(c, m) _Static_assert(c, m)
#endif
ASSERT(sizeof(void *) == 8 && sizeof(size_t) == 8, "baseline is for 64-bit targets");
ASSERT(sizeof(vo4_status) == 4 && sizeof(vo4_bool) == 1, "scalar ABI");
ASSERT(sizeof(vo4_buffer) == 16 && offsetof(vo4_buffer, data) == 0 &&
       offsetof(vo4_buffer, length) == 8, "buffer layout");
ASSERT(sizeof(vo4_error) == 24 && offsetof(vo4_error, name) == 0 &&
       offsetof(vo4_error, path) == 8 && offsetof(vo4_error, line) == 16, "error layout");
ASSERT(VO4_OK == 0 && VO4_INVALID_ARGUMENT == 1 && VO4_BUSY == 2 &&
       VO4_REENTRANT == 3 && VO4_FAILED == 4 && VO4_PLATFORM_ERROR == 5 &&
       VO4_EXCEPTION == 6 && VO4_FATAL == 7 && VO4_BUFFER_TOO_SMALL == 8, "statuses");
#ifdef __cplusplus
template <typename A, typename B> struct same { enum { value = 0 }; };
template <typename A> struct same<A, A> { enum { value = 1 }; };
ASSERT((same<vo4_bool, bool>::value), "C++ bool");
ASSERT((same<decltype(&vo4_p7_exports_invert), vo4_status (*)(vo4_context *, bool, bool *)>::value), "bool signature");
#else
ASSERT(_Generic(&vo4_p7_exports_invert, vo4_status (*)(vo4_context *, _Bool, _Bool *): 1, default: 0), "bool signature");
ASSERT(_Generic(&vo4_p7_exports_echo_f32, vo4_status (*)(vo4_context *, float, float *): 1, default: 0), "float signature");
#endif

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "baseline check failed at %d: %s\n", __LINE__, #c); return 1; } } while (0)
#define ECHO(name, type, value) do { \
    type result = (type)0; \
    CHECK(vo4_p7_exports_echo_##name(ctx, (type)(value), &result) == VO4_OK); \
    CHECK(result == (type)(value)); \
} while (0)

int main(void) {
    vo4_context *ctx = 0;
    vo4_buffer text = {0, 0}, bytes = {0, 0};
    vo4_error error = {0, 0, 0};
    unsigned char sentinel = 42;
    const unsigned char input[] = {'a', 0, 'b'};
    char message[1024] = "unchanged";
    size_t required = 0;
    int64_t value = 123;
    uint32_t scalar = 0;
    vo4_bool flag = 0;
    uint32_t version = vo4_p7_exports_abi_version();
    CHECK(vo4_p7_exports_ABI_VERSION == UINT32_C(0x00020000));
    CHECK(vo4_abi_compatible(version, vo4_p7_exports_ABI_VERSION));
    CHECK(!vo4_abi_compatible(UINT32_C(0x00010000), vo4_p7_exports_ABI_VERSION));
    CHECK(!vo4_abi_compatible(UINT32_C(0x00030000), vo4_p7_exports_ABI_VERSION));
    CHECK(vo4_abi_compatible(UINT32_C(0x00020001), vo4_p7_exports_ABI_VERSION));
    CHECK(!vo4_abi_compatible(UINT32_C(0x00020000), UINT32_C(0x00020001)));
    CHECK(vo4_p7_exports_context_create(0) == VO4_INVALID_ARGUMENT);
    CHECK(vo4_p7_exports_context_create(&ctx) == VO4_OK && ctx);
    CHECK(vo4_p7_exports_add(ctx, 19, 23, &value) == VO4_OK && value == 42);
    CHECK(vo4_p7_exports_succeed(ctx) == VO4_OK);
    ECHO(i8, int8_t, INT8_MIN); ECHO(i8, int8_t, INT8_MAX);
    ECHO(i16, int16_t, INT16_MIN); ECHO(i16, int16_t, INT16_MAX);
    ECHO(i32, int32_t, INT32_MIN); ECHO(i32, int32_t, INT32_MAX);
    ECHO(i64, int64_t, INT64_MIN); ECHO(i64, int64_t, INT64_MAX);
    ECHO(u8, uint8_t, UINT8_MAX); ECHO(u16, uint16_t, UINT16_MAX);
    ECHO(u32, uint32_t, UINT32_MAX); ECHO(u64, uint64_t, UINT64_MAX);
    ECHO(f32, float, -123.25f); ECHO(f64, double, 1234567.125);
    CHECK(vo4_p7_exports_invert(ctx, 0, &flag) == VO4_OK && flag);
    CHECK(vo4_p7_exports_invert(ctx, 1, &flag) == VO4_OK && !flag);
    CHECK(vo4_p7_exports_echo_char4(ctx, UINT32_C(0x1f600), &scalar) == VO4_OK && scalar == UINT32_C(0x1f600));
    scalar = 42;
    CHECK(vo4_p7_exports_echo_char4(ctx, UINT32_C(0xd800), &scalar) == VO4_INVALID_ARGUMENT && scalar == 42);
    CHECK(vo4_p7_exports_echo(ctx, input, sizeof(input), &text) == VO4_OK);
    CHECK(text.length == sizeof(input) && memcmp(text.data, input, sizeof(input)) == 0);
    CHECK(vo4_p7_exports_buffer_release(&text) == VO4_OK && !text.data && !text.length);
    CHECK(vo4_p7_exports_transform(ctx, input, sizeof(input), &bytes, &value) == VO4_OK);
    CHECK(value == 4 && bytes.length == 4 && bytes.data[0] == 255 &&
          bytes.data[1] == 0 && bytes.data[2] == 'b' && bytes.data[3] == 128);
    CHECK(vo4_p7_exports_buffer_release(&bytes) == VO4_OK && !bytes.data && !bytes.length);
    text.data = &sentinel; text.length = 17;
    CHECK(vo4_p7_exports_fail_text(ctx, input, sizeof(input), &text) == VO4_EXCEPTION);
    CHECK(text.data == &sentinel && text.length == 17);
    CHECK(vo4_p7_exports_last_error(ctx, &error) == VO4_OK && error.name &&
          strcmp(error.name, "Failure") == 0 && error.path && error.line > 0);
    CHECK(vo4_p7_exports_last_error_message(ctx, message, 2, &required) == VO4_BUFFER_TOO_SMALL &&
          strcmp(message, "unchanged") == 0 && required > 2 && required <= sizeof(message));
    CHECK(vo4_p7_exports_last_error_message(ctx, message, sizeof(message), &required) == VO4_OK &&
          strncmp(message, "Failure at ", 11) == 0 && strlen(message) + 1 == required);
    bytes.data = &sentinel; bytes.length = 19;
    CHECK(vo4_p7_exports_fail_buffer(ctx, input, sizeof(input), &bytes) == VO4_EXCEPTION);
    CHECK(bytes.data == &sentinel && bytes.length == 19);
    value = 123;
    CHECK(vo4_p7_exports_throw_error(ctx, &value) == VO4_EXCEPTION && value == 123);
    CHECK(vo4_p7_exports_add(ctx, 1, 2, &value) == VO4_OK && value == 3);
    CHECK(vo4_p7_exports_last_error(ctx, &error) == VO4_OK && !error.name);
    value = 123;
    CHECK(vo4_p7_exports_divide(ctx, 1, 0, &value) == VO4_FATAL && value == 123);
    /* A poisoned context is destroy-only. */
    value = 123;
    CHECK(vo4_p7_exports_add(ctx, 1, 2, &value) == VO4_FAILED && value == 123);
    CHECK(vo4_p7_exports_context_destroy(ctx) == VO4_OK);
    return 0;
}
