#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#include <float.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#endif

static void meo_arithmetic_error(void) {
    fputs("MEO integer arithmetic error\n", stderr);
    meo_cleanup_and_exit();
}

static int64_t meo_integer_checked(int64_t value, int64_t minimum, int64_t maximum) {
    if (value < minimum || value > maximum) meo_arithmetic_error();
    return value;
}

static int64_t meo_integer_try_range(int64_t value, int64_t minimum, int64_t maximum, uint8_t *present) {
    if (value < minimum || value > maximum) { *present = 0; return 0; }
    return value;
}

static uint64_t meo_u64_try_from_int64(int64_t value, uint8_t *present) {
    if (value < 0) { *present = 0; return 0; }
    return (uint64_t)value;
}

static int64_t meo_u64_try_to_int64(uint64_t value, uint64_t maximum, uint8_t *present) {
    if (value > maximum) { *present = 0; return 0; }
    return (int64_t)value;
}

static void meo_numeric_conversion_format(void);
static uint64_t meo_float64_try_uint64(double value, uint8_t *present) {
    meo_numeric_conversion_format();
    if (!(value > -1.0 && value < 18446744073709551616.0)) { *present = 0; return 0; }
    *present = 1; return (uint64_t)value;
}

static double meo_uint64_to_float64(uint64_t value) {
    meo_numeric_conversion_format();
    uint64_t scan = value; int bits = 0;
    while (scan) { ++bits; scan >>= 1; }
    if (bits <= 53) return (double)value;
    int shift = bits - 53;
    uint64_t rounded = value >> shift, remainder = value & ((UINT64_C(1) << shift) - 1);
    uint64_t half = UINT64_C(1) << (shift - 1);
    if (remainder > half || (remainder == half && (rounded & 1))) ++rounded;
    return (double)rounded * (double)(UINT64_C(1) << shift);
}

static float meo_uint64_to_float32(uint64_t value) {
#if FLT_RADIX != 2 || FLT_MANT_DIG != 24 || FLT_MAX_EXP != 128
    fputs("MEO numeric conversion requires binary32 float32\n", stderr);
    meo_cleanup_and_exit();
#endif
    uint64_t scan = value; int bits = 0;
    while (scan) { ++bits; scan >>= 1; }
    if (bits <= 24) return (float)value;
    int shift = bits - 24;
    uint64_t rounded = value >> shift, remainder = value & ((UINT64_C(1) << shift) - 1);
    uint64_t half = UINT64_C(1) << (shift - 1);
    if (remainder > half || (remainder == half && (rounded & 1))) ++rounded;
    return (float)rounded * (float)(UINT64_C(1) << shift);
}

static void meo_numeric_conversion_format(void) {
#if FLT_RADIX != 2 || DBL_MANT_DIG != 53 || DBL_MAX_EXP != 1024
    fputs("MEO numeric conversion requires binary64 float64\n", stderr);
    meo_cleanup_and_exit();
#endif
}

static double meo_int64_to_float64(int64_t value) {
    meo_numeric_conversion_format();
    uint64_t magnitude = value < 0 ? (uint64_t)(-(value + 1)) + 1 : (uint64_t)value;
    uint64_t scan = magnitude;
    int bits = 0;
    while (scan) { ++bits; scan >>= 1; }
    if (bits <= 53) return (double)value;
    int shift = bits - 53;
    uint64_t rounded = magnitude >> shift;
    uint64_t remainder = magnitude & ((UINT64_C(1) << shift) - 1);
    uint64_t half = UINT64_C(1) << (shift - 1);
    if (remainder > half || (remainder == half && (rounded & 1))) ++rounded;
    double result = (double)rounded * (double)(UINT64_C(1) << shift);
    return value < 0 ? -result : result;
}

static int64_t meo_float64_try_int64(double value, uint8_t *present) {
    meo_numeric_conversion_format();
    if (!(value >= -9223372036854775808.0 && value < 9223372036854775808.0)) {
        *present = 0; return 0;
    }
    *present = 1;
    return (int64_t)value;
}

static uint32_t meo_char4_try_from_int64(int64_t value, uint8_t *present) {
    if (value < 0 || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) {
        *present = 0; return 0;
    }
    *present = 1; return (uint32_t)value;
}

static uint32_t meo_char4_try_from_uint64(uint64_t value, uint8_t *present) {
    if (value > UINT64_C(0x10ffff) || (value >= UINT64_C(0xd800) && value <= UINT64_C(0xdfff))) {
        *present = 0; return 0;
    }
    *present = 1; return (uint32_t)value;
}

static uint32_t meo_char4_try_from_float64(double value, uint8_t *present) {
    int64_t scalar = meo_float64_try_int64(value, present);
    if (!*present) return 0;
    return meo_char4_try_from_int64(scalar, present);
}

static float meo_int64_to_float32(int64_t value) {
#if FLT_RADIX != 2 || FLT_MANT_DIG != 24 || FLT_MAX_EXP != 128
    fputs("MEO numeric conversion requires binary32 float32\n", stderr);
    meo_cleanup_and_exit();
#endif
    uint64_t magnitude = value < 0 ? (uint64_t)(-(value + 1)) + 1 : (uint64_t)value;
    uint64_t scan = magnitude;
    int bits = 0;
    while (scan) { ++bits; scan >>= 1; }
    if (bits <= 24) return (float)value;
    int shift = bits - 24;
    uint64_t rounded = magnitude >> shift;
    uint64_t remainder = magnitude & ((UINT64_C(1) << shift) - 1);
    uint64_t half = UINT64_C(1) << (shift - 1);
    if (remainder > half || (remainder == half && (rounded & 1))) ++rounded;
    float result = (float)rounded * (float)(UINT64_C(1) << shift);
    return value < 0 ? -result : result;
}

static float meo_float64_try_float32(double value, uint8_t *present) {
    meo_numeric_conversion_format();
#if FLT_RADIX != 2 || FLT_MANT_DIG != 24 || FLT_MAX_EXP != 128
    fputs("MEO numeric conversion requires binary32 float32\n", stderr);
    meo_cleanup_and_exit();
#endif
    if (sizeof(float) != 4 || sizeof(double) != 8) {
        fputs("MEO numeric conversion requires binary32 and binary64\n", stderr);
        meo_cleanup_and_exit();
    }
    uint64_t bits;
    uint32_t result;
    memcpy(&bits, &value, sizeof bits);
    uint32_t sign = (uint32_t)(bits >> 32) & UINT32_C(0x80000000);
    unsigned exponent = (unsigned)((bits >> 52) & 0x7ff);
    uint64_t fraction = bits & UINT64_C(0xfffffffffffff);
    *present = 1;
    if (exponent == 0x7ff) {
        result = sign | (fraction ? UINT32_C(0x7fc00000) : UINT32_C(0x7f800000));
    } else if (!exponent || (int)exponent - 1023 < -150) {
        result = sign;
    } else {
        int e = (int)exponent - 1023;
        uint64_t mantissa = fraction | (UINT64_C(1) << 52);
        int shift = e >= -126 ? 29 : -e - 97;
        uint64_t rounded = mantissa >> shift;
        uint64_t remainder = mantissa & ((UINT64_C(1) << shift) - 1);
        uint64_t half = UINT64_C(1) << (shift - 1);
        if (remainder > half || (remainder == half && (rounded & 1))) ++rounded;
        if (e >= -126) {
            if (rounded == (UINT64_C(1) << 24)) { rounded >>= 1; ++e; }
            if (e > 127) { *present = 0; return 0; }
            result = sign | ((uint32_t)(e + 127) << 23) | ((uint32_t)rounded & UINT32_C(0x7fffff));
        } else {
            result = sign | (uint32_t)rounded;
        }
    }
    float output;
    memcpy(&output, &result, sizeof output);
    return output;
}

static int meo_native_int_checked(int64_t value, const char *error) {
    if (value < INT_MIN || value > INT_MAX) {
        fputs(error, stderr);
        meo_cleanup_and_exit();
    }
    return (int)value;
}

static int meo_native_int_arg(int64_t value) {
    return meo_native_int_checked(value, "MEO c_int argument out of range\n");
}

static int meo_native_int_field(int64_t value) {
    return meo_native_int_checked(value, "MEO c_int field out of range\n");
}

static void meo_native_integer_unsupported(const char *type);
static int64_t meo_native_int_result(int value) {
    if (sizeof(int) > sizeof(int64_t) || INT_MIN < INT64_MIN || INT_MAX > INT64_MAX)
        meo_native_integer_unsupported("int");
    return (int64_t)value;
}

static size_t meo_native_size_arg(uint64_t value) {
    if (value > (uint64_t)SIZE_MAX) {
        fputs("MEO c_size_t argument out of range\n", stderr);
        meo_cleanup_and_exit();
    }
    return (size_t)value;
}

static size_t meo_native_size_signed_arg(int64_t value) {
    if (value < 0) {
        fputs("MEO c_size_t argument out of range\n", stderr);
        meo_cleanup_and_exit();
    }
    return meo_native_size_arg((uint64_t)value);
}

static uint64_t meo_native_size_result(size_t value) {
#if SIZE_MAX > UINT64_MAX
    if (value > UINT64_MAX) {
        fputs("MEO c_size_t result out of range\n", stderr);
        meo_cleanup_and_exit();
    }
#endif
    return (uint64_t)value;
}

static char meo_native_char_arg(int64_t value) {
    if (sizeof(char) > sizeof(int64_t) || CHAR_MIN < INT64_MIN || CHAR_MAX > INT64_MAX)
        meo_native_integer_unsupported("char");
    if (value < (int64_t)CHAR_MIN || value > (int64_t)CHAR_MAX) {
        fputs("MEO c_char argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (char)value;
}
static int64_t meo_native_char_result(char value) {
    if (sizeof(char) > sizeof(int64_t) || CHAR_MIN < INT64_MIN || CHAR_MAX > INT64_MAX)
        meo_native_integer_unsupported("char");
    return (int64_t)value;
}
static signed char meo_native_schar_arg(int64_t value) {
    if (sizeof(signed char) > sizeof(int64_t) || SCHAR_MIN < INT64_MIN || SCHAR_MAX > INT64_MAX)
        meo_native_integer_unsupported("signed char");
    if (value < (int64_t)SCHAR_MIN || value > (int64_t)SCHAR_MAX) {
        fputs("MEO c_signed_char argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (signed char)value;
}
static int64_t meo_native_schar_result(signed char value) {
    if (sizeof(signed char) > sizeof(int64_t) || SCHAR_MIN < INT64_MIN || SCHAR_MAX > INT64_MAX)
        meo_native_integer_unsupported("signed char");
    return (int64_t)value;
}
static unsigned char meo_native_uchar_arg(uint64_t value) {
    if (sizeof(unsigned char) > sizeof(uint64_t) || UCHAR_MAX > UINT64_MAX)
        meo_native_integer_unsupported("unsigned char");
    if (value > (uint64_t)UCHAR_MAX) {
        fputs("MEO c_unsigned_char argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (unsigned char)value;
}
static unsigned char meo_native_uchar_signed_arg(int64_t value) {
    if (value < 0) {
        fputs("MEO c_unsigned_char argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return meo_native_uchar_arg((uint64_t)value);
}
static uint64_t meo_native_uchar_result(unsigned char value) {
    if (sizeof(unsigned char) > sizeof(uint64_t) || UCHAR_MAX > UINT64_MAX)
        meo_native_integer_unsupported("unsigned char");
    return (uint64_t)value;
}
static short meo_native_short_arg(int64_t value) {
    if (sizeof(short) > sizeof(int64_t) || SHRT_MIN < INT64_MIN || SHRT_MAX > INT64_MAX)
        meo_native_integer_unsupported("short");
    if (value < (int64_t)SHRT_MIN || value > (int64_t)SHRT_MAX) {
        fputs("MEO c_short argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (short)value;
}
static int64_t meo_native_short_result(short value) {
    if (sizeof(short) > sizeof(int64_t) || SHRT_MIN < INT64_MIN || SHRT_MAX > INT64_MAX)
        meo_native_integer_unsupported("short");
    return (int64_t)value;
}
static unsigned short meo_native_ushort_arg(uint64_t value) {
    if (sizeof(unsigned short) > sizeof(uint64_t) || USHRT_MAX > UINT64_MAX)
        meo_native_integer_unsupported("unsigned short");
    if (value > (uint64_t)USHRT_MAX) {
        fputs("MEO c_unsigned_short argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (unsigned short)value;
}
static unsigned short meo_native_ushort_signed_arg(int64_t value) {
    if (value < 0) {
        fputs("MEO c_unsigned_short argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return meo_native_ushort_arg((uint64_t)value);
}
static uint64_t meo_native_ushort_result(unsigned short value) {
    if (sizeof(unsigned short) > sizeof(uint64_t) || USHRT_MAX > UINT64_MAX)
        meo_native_integer_unsupported("unsigned short");
    return (uint64_t)value;
}
static unsigned int meo_native_uint_arg(uint64_t value) {
    if (sizeof(unsigned int) > sizeof(uint64_t) || UINT_MAX > UINT64_MAX)
        meo_native_integer_unsupported("unsigned int");
    if (value > (uint64_t)UINT_MAX) {
        fputs("MEO c_unsigned_int argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (unsigned int)value;
}
static unsigned int meo_native_uint_signed_arg(int64_t value) {
    if (value < 0) {
        fputs("MEO c_unsigned_int argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return meo_native_uint_arg((uint64_t)value);
}
static uint64_t meo_native_uint_result(unsigned int value) {
    if (sizeof(unsigned int) > sizeof(uint64_t) || UINT_MAX > UINT64_MAX)
        meo_native_integer_unsupported("unsigned int");
    return (uint64_t)value;
}
static long long meo_native_llong_arg(int64_t value) {
    if (sizeof(long long) > sizeof(int64_t) || LLONG_MIN < INT64_MIN || LLONG_MAX > INT64_MAX)
        meo_native_integer_unsupported("long long");
    if (value < (int64_t)LLONG_MIN || value > (int64_t)LLONG_MAX) {
        fputs("MEO c_long_long argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (long long)value;
}
static int64_t meo_native_llong_result(long long value) {
    if (sizeof(long long) > sizeof(int64_t) || LLONG_MIN < INT64_MIN || LLONG_MAX > INT64_MAX)
        meo_native_integer_unsupported("long long");
    return (int64_t)value;
}
static unsigned long long meo_native_ullong_arg(uint64_t value) {
    if (sizeof(unsigned long long) > sizeof(uint64_t) || ULLONG_MAX > UINT64_MAX)
        meo_native_integer_unsupported("unsigned long long");
    if (value > (uint64_t)ULLONG_MAX) {
        fputs("MEO c_unsigned_long_long argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (unsigned long long)value;
}
static unsigned long long meo_native_ullong_signed_arg(int64_t value) {
    if (value < 0) {
        fputs("MEO c_unsigned_long_long argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return meo_native_ullong_arg((uint64_t)value);
}
static uint64_t meo_native_ullong_result(unsigned long long value) {
    if (sizeof(unsigned long long) > sizeof(uint64_t) || ULLONG_MAX > UINT64_MAX)
        meo_native_integer_unsupported("unsigned long long");
    return (uint64_t)value;
}

static intmax_t meo_native_intmax_arg(int64_t value) {
    if (INTMAX_MIN < INT64_MIN || INTMAX_MAX > INT64_MAX)
        meo_native_integer_unsupported("intmax_t");
    if (value < INTMAX_MIN || value > INTMAX_MAX) {
        fputs("MEO c_intmax_t argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (intmax_t)value;
}
static int64_t meo_native_intmax_result(intmax_t value) {
    if (INTMAX_MIN < INT64_MIN || INTMAX_MAX > INT64_MAX)
        meo_native_integer_unsupported("intmax_t");
    return (int64_t)value;
}
static uintmax_t meo_native_uintmax_arg(uint64_t value) {
    if (UINTMAX_MAX > UINT64_MAX)
        meo_native_integer_unsupported("uintmax_t");
    if (value > UINTMAX_MAX) {
        fputs("MEO c_uintmax_t argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (uintmax_t)value;
}
static uintmax_t meo_native_uintmax_signed_arg(int64_t value) {
    if (value < 0) {
        fputs("MEO c_uintmax_t argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return meo_native_uintmax_arg((uint64_t)value);
}
static uint64_t meo_native_uintmax_result(uintmax_t value) {
    if (UINTMAX_MAX > UINT64_MAX)
        meo_native_integer_unsupported("uintmax_t");
    return (uint64_t)value;
}

static void meo_native_integer_unsupported(const char *type) {
    fprintf(stderr, "MEO unsupported C integer width for %s\n", type);
    meo_cleanup_and_exit();
}

static long meo_native_long_arg(int64_t value) {
    if (sizeof(long) > sizeof(int64_t) || LONG_MIN < INT64_MIN || LONG_MAX > INT64_MAX)
        meo_native_integer_unsupported("long");
    if (value < (int64_t)LONG_MIN || value > (int64_t)LONG_MAX) {
        fputs("MEO c_long argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (long)value;
}
static int64_t meo_native_long_result(long value) {
    if (sizeof(long) > sizeof(int64_t) || LONG_MIN < INT64_MIN || LONG_MAX > INT64_MAX)
        meo_native_integer_unsupported("long");
    return (int64_t)value;
}

static unsigned long meo_native_ulong_arg(uint64_t value) {
    if (sizeof(unsigned long) > sizeof(uint64_t) || ULONG_MAX > UINT64_MAX)
        meo_native_integer_unsupported("unsigned long");
    if (value > (uint64_t)ULONG_MAX) {
        fputs("MEO c_unsigned_long argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (unsigned long)value;
}
static unsigned long meo_native_ulong_signed_arg(int64_t value) {
    if (value < 0) {
        fputs("MEO c_unsigned_long argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return meo_native_ulong_arg((uint64_t)value);
}
static uint64_t meo_native_ulong_result(unsigned long value) {
    if (sizeof(unsigned long) > sizeof(uint64_t) || ULONG_MAX > UINT64_MAX)
        meo_native_integer_unsupported("unsigned long");
    return (uint64_t)value;
}

static ptrdiff_t meo_native_ptrdiff_arg(int64_t value) {
    if (sizeof(ptrdiff_t) > sizeof(int64_t) || PTRDIFF_MIN < INT64_MIN || PTRDIFF_MAX > INT64_MAX)
        meo_native_integer_unsupported("ptrdiff_t");
    if (value < (int64_t)PTRDIFF_MIN || value > (int64_t)PTRDIFF_MAX) {
        fputs("MEO c_ptrdiff_t argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (ptrdiff_t)value;
}
static int64_t meo_native_ptrdiff_result(ptrdiff_t value) {
    if (sizeof(ptrdiff_t) > sizeof(int64_t) || PTRDIFF_MIN < INT64_MIN || PTRDIFF_MAX > INT64_MAX)
        meo_native_integer_unsupported("ptrdiff_t");
    return (int64_t)value;
}

static intptr_t meo_native_intptr_arg(int64_t value) {
    if (sizeof(intptr_t) > sizeof(int64_t) || INTPTR_MIN < INT64_MIN || INTPTR_MAX > INT64_MAX)
        meo_native_integer_unsupported("intptr_t");
    if (value < (int64_t)INTPTR_MIN || value > (int64_t)INTPTR_MAX) {
        fputs("MEO c_intptr_t argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (intptr_t)value;
}
static int64_t meo_native_intptr_result(intptr_t value) {
    if (sizeof(intptr_t) > sizeof(int64_t) || INTPTR_MIN < INT64_MIN || INTPTR_MAX > INT64_MAX)
        meo_native_integer_unsupported("intptr_t");
    return (int64_t)value;
}

static uintptr_t meo_native_uintptr_arg(uint64_t value) {
    if (sizeof(uintptr_t) > sizeof(uint64_t) || UINTPTR_MAX > UINT64_MAX)
        meo_native_integer_unsupported("uintptr_t");
    if (value > (uint64_t)UINTPTR_MAX) {
        fputs("MEO c_uintptr_t argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return (uintptr_t)value;
}
static uintptr_t meo_native_uintptr_signed_arg(int64_t value) {
    if (value < 0) {
        fputs("MEO c_uintptr_t argument out of range\n", stderr); meo_cleanup_and_exit();
    }
    return meo_native_uintptr_arg((uint64_t)value);
}
static uint64_t meo_native_uintptr_result(uintptr_t value) {
    if (sizeof(uintptr_t) > sizeof(uint64_t) || UINTPTR_MAX > UINT64_MAX)
        meo_native_integer_unsupported("uintptr_t");
    return (uint64_t)value;
}

static int64_t meo_add(int64_t a, int64_t b) {
    if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b))
        meo_arithmetic_error();
    return a + b;
}

static int64_t meo_sub(int64_t a, int64_t b) {
    if ((b > 0 && a < INT64_MIN + b) || (b < 0 && a > INT64_MAX + b))
        meo_arithmetic_error();
    return a - b;
}

static int64_t meo_mul(int64_t a, int64_t b) {
    if (a > 0 && ((b > 0 && a > INT64_MAX / b) || b < INT64_MIN / a))
        meo_arithmetic_error();
    if (a < 0 && ((b > 0 && a < INT64_MIN / b) || (b < 0 && a < INT64_MAX / b)))
        meo_arithmetic_error();
    return a * b;
}

static int64_t meo_div(int64_t a, int64_t b) {
    if (b == 0 || (a == INT64_MIN && b == -1))
        meo_arithmetic_error();
    return a / b;
}

static int64_t meo_mod(int64_t a, int64_t b) {
    if (b == 0)
        meo_arithmetic_error();
    return b == -1 ? 0 : a % b;
}

static uint64_t meo_u64_add(uint64_t a, uint64_t b) {
    if (a > UINT64_MAX - b) meo_arithmetic_error(); return a + b;
}
static uint64_t meo_u64_sub(uint64_t a, uint64_t b) {
    if (a < b) meo_arithmetic_error(); return a - b;
}
static uint64_t meo_u64_mul(uint64_t a, uint64_t b) {
    if (b && a > UINT64_MAX / b) meo_arithmetic_error(); return a * b;
}
static uint64_t meo_u64_div(uint64_t a, uint64_t b) {
    if (!b) meo_arithmetic_error(); return a / b;
}
static uint64_t meo_u64_mod(uint64_t a, uint64_t b) {
    if (!b) meo_arithmetic_error(); return a % b;
}
