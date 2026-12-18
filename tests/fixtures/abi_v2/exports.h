/* Frozen generated header for exports.vo4, ABI 0x00020000.
 * Snapshot: never regenerate or update when adding current-ABI coverage. */
#include <stdint.h>
#include <stddef.h>
#if defined(VO4_ABI_VERSION_MAJOR) && VO4_ABI_VERSION_MAJOR != 2
#error Incompatible Vo4 C ABI headers
#endif
#ifndef VO4_ABI_VERSION_MAJOR
#define VO4_ABI_VERSION_MAJOR 2
#endif
#ifndef VO4_C_ABI_COMPAT_DEFINED
#define VO4_C_ABI_COMPAT_DEFINED
static inline int vo4_abi_compatible(uint32_t actual, uint32_t required) {
    return (actual >> 16) == (required >> 16) && (actual & 0xffffu) >= (required & 0xffffu);
}
#endif
#ifndef VO4_C_ABI_TYPES_DEFINED
#define VO4_C_ABI_TYPES_DEFINED
typedef struct VoLibraryContext vo4_context;
typedef int32_t vo4_status;
#ifdef __cplusplus
typedef bool vo4_bool;
#else
typedef _Bool vo4_bool;
#endif
typedef struct { unsigned char *data; size_t length; } vo4_buffer;
typedef struct { const char *name, *path; int32_t line; } vo4_error;
enum { VO4_OK, VO4_INVALID_ARGUMENT, VO4_BUSY, VO4_REENTRANT,
       VO4_FAILED, VO4_PLATFORM_ERROR, VO4_EXCEPTION, VO4_FATAL, VO4_BUFFER_TOO_SMALL };
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define vo4_p7_exports_ABI_VERSION UINT32_C(0x00020000)
uint32_t vo4_p7_exports_abi_version(void);
vo4_status vo4_p7_exports_context_create(vo4_context **result);
vo4_status vo4_p7_exports_context_destroy(vo4_context *context);
vo4_status vo4_p7_exports_last_error(vo4_context *context, vo4_error *result);
vo4_status vo4_p7_exports_last_error_message(vo4_context *context, char *buffer, size_t capacity, size_t *required);
vo4_status vo4_p7_exports_buffer_release(vo4_buffer *buffer);
vo4_status vo4_p7_exports_echo_i8(vo4_context *context, int8_t argument_0, int8_t *result);
vo4_status vo4_p7_exports_echo_i16(vo4_context *context, int16_t argument_0, int16_t *result);
vo4_status vo4_p7_exports_echo_i32(vo4_context *context, int32_t argument_0, int32_t *result);
vo4_status vo4_p7_exports_echo_i64(vo4_context *context, int64_t argument_0, int64_t *result);
vo4_status vo4_p7_exports_echo_u8(vo4_context *context, uint8_t argument_0, uint8_t *result);
vo4_status vo4_p7_exports_echo_u16(vo4_context *context, uint16_t argument_0, uint16_t *result);
vo4_status vo4_p7_exports_echo_u32(vo4_context *context, uint32_t argument_0, uint32_t *result);
vo4_status vo4_p7_exports_echo_u64(vo4_context *context, uint64_t argument_0, uint64_t *result);
vo4_status vo4_p7_exports_echo_f32(vo4_context *context, float argument_0, float *result);
vo4_status vo4_p7_exports_echo_f64(vo4_context *context, double argument_0, double *result);
vo4_status vo4_p7_exports_invert(vo4_context *context, vo4_bool argument_0, vo4_bool *result);
vo4_status vo4_p7_exports_echo_char4(vo4_context *context, uint32_t argument_0, uint32_t *result);
vo4_status vo4_p7_exports_add(vo4_context *context, int64_t argument_0, int64_t argument_1, int64_t *result);
vo4_status vo4_p7_exports_succeed(vo4_context *context);
vo4_status vo4_p7_exports_echo(vo4_context *context, const unsigned char *argument_0, size_t argument_0_length, vo4_buffer *result);
vo4_status vo4_p7_exports_transform(vo4_context *context, const unsigned char *argument_0, size_t argument_0_length, vo4_buffer *argument_0_result, int64_t *result);
vo4_status vo4_p7_exports_fail_text(vo4_context *context, const unsigned char *argument_0, size_t argument_0_length, vo4_buffer *result);
vo4_status vo4_p7_exports_fail_buffer(vo4_context *context, const unsigned char *argument_0, size_t argument_0_length, vo4_buffer *argument_0_result);
vo4_status vo4_p7_exports_throw_error(vo4_context *context, int64_t *result);
vo4_status vo4_p7_exports_divide(vo4_context *context, int64_t argument_0, int64_t argument_1, int64_t *result);
#ifdef __cplusplus
}
#endif
