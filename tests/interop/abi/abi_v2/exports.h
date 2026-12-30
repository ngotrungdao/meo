/* Frozen generated header for exports.meo, ABI 0x00020000.
 * Snapshot: never regenerate or update when adding current-ABI coverage. */
#include <stdint.h>
#include <stddef.h>
#if defined(MEO_ABI_VERSION_MAJOR) && MEO_ABI_VERSION_MAJOR != 2
#error Incompatible Meo C ABI headers
#endif
#ifndef MEO_ABI_VERSION_MAJOR
#define MEO_ABI_VERSION_MAJOR 2
#endif
#ifndef MEO_C_ABI_COMPAT_DEFINED
#define MEO_C_ABI_COMPAT_DEFINED
static inline int meo_abi_compatible(uint32_t actual, uint32_t required) {
    return (actual >> 16) == (required >> 16) && (actual & 0xffffu) >= (required & 0xffffu);
}
#endif
#ifndef MEO_C_ABI_TYPES_DEFINED
#define MEO_C_ABI_TYPES_DEFINED
typedef struct MeoLibraryContext meo_context;
typedef int32_t meo_status;
#ifdef __cplusplus
typedef bool meo_bool;
#else
typedef _Bool meo_bool;
#endif
typedef struct { unsigned char *data; size_t length; } meo_buffer;
typedef struct { const char *name, *path; int32_t line; } meo_error;
enum { MEO_OK, MEO_INVALID_ARGUMENT, MEO_BUSY, MEO_REENTRANT,
       MEO_FAILED, MEO_PLATFORM_ERROR, MEO_EXCEPTION, MEO_FATAL, MEO_BUFFER_TOO_SMALL };
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define meo_p7_exports_ABI_VERSION UINT32_C(0x00020000)
uint32_t meo_p7_exports_abi_version(void);
meo_status meo_p7_exports_context_create(meo_context **result);
meo_status meo_p7_exports_context_destroy(meo_context *context);
meo_status meo_p7_exports_last_error(meo_context *context, meo_error *result);
meo_status meo_p7_exports_last_error_message(meo_context *context, char *buffer, size_t capacity, size_t *required);
meo_status meo_p7_exports_buffer_release(meo_buffer *buffer);
meo_status meo_p7_exports_echo_i8(meo_context *context, int8_t argument_0, int8_t *result);
meo_status meo_p7_exports_echo_i16(meo_context *context, int16_t argument_0, int16_t *result);
meo_status meo_p7_exports_echo_i32(meo_context *context, int32_t argument_0, int32_t *result);
meo_status meo_p7_exports_echo_i64(meo_context *context, int64_t argument_0, int64_t *result);
meo_status meo_p7_exports_echo_u8(meo_context *context, uint8_t argument_0, uint8_t *result);
meo_status meo_p7_exports_echo_u16(meo_context *context, uint16_t argument_0, uint16_t *result);
meo_status meo_p7_exports_echo_u32(meo_context *context, uint32_t argument_0, uint32_t *result);
meo_status meo_p7_exports_echo_u64(meo_context *context, uint64_t argument_0, uint64_t *result);
meo_status meo_p7_exports_echo_f32(meo_context *context, float argument_0, float *result);
meo_status meo_p7_exports_echo_f64(meo_context *context, double argument_0, double *result);
meo_status meo_p7_exports_invert(meo_context *context, meo_bool argument_0, meo_bool *result);
meo_status meo_p7_exports_echo_char4(meo_context *context, uint32_t argument_0, uint32_t *result);
meo_status meo_p7_exports_add(meo_context *context, int64_t argument_0, int64_t argument_1, int64_t *result);
meo_status meo_p7_exports_succeed(meo_context *context);
meo_status meo_p7_exports_echo(meo_context *context, const unsigned char *argument_0, size_t argument_0_length, meo_buffer *result);
meo_status meo_p7_exports_transform(meo_context *context, const unsigned char *argument_0, size_t argument_0_length, meo_buffer *argument_0_result, int64_t *result);
meo_status meo_p7_exports_fail_text(meo_context *context, const unsigned char *argument_0, size_t argument_0_length, meo_buffer *result);
meo_status meo_p7_exports_fail_buffer(meo_context *context, const unsigned char *argument_0, size_t argument_0_length, meo_buffer *argument_0_result);
meo_status meo_p7_exports_throw_error(meo_context *context, int64_t *result);
meo_status meo_p7_exports_divide(meo_context *context, int64_t argument_0, int64_t argument_1, int64_t *result);
#ifdef __cplusplus
}
#endif
