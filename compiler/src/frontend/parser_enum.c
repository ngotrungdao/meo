#include "parser_internal.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

int parser_enum_backing(Parser *p) {
    Token token = p->token;
    static const char *names[] = {
        "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64"
    };
    if (token.kind != NAME)
        fail("expected an integer enum backing type");
    for (int i = 0; i < (int)(sizeof names / sizeof names[0]); ++i) {
        if (equal(token.text, names[i])) {
            advance(p);
            return i;
        }
    }
    fail("unsupported enum backing type '%s'", token.text);
    return ENUM_I32;
}

static int64_t enum_signed_value(Parser *p) {
    int negative = take(p, "-");
    Token token = p->token;
    char *end;
    unsigned long long magnitude;
    if (token.kind != NUMBER || strpbrk(token.text, ".eExX"))
        fail("enum member values must be integer literals");
    errno = 0;
    magnitude = strtoull(token.text, &end, 10);
    if (errno == ERANGE || *end)
        fail("enum member value is out of range");
    advance(p);
    if (negative) {
        if (magnitude > (unsigned long long)INT64_MAX + 1)
            fail("enum member value is out of range");
        return magnitude == (unsigned long long)INT64_MAX + 1 ?
               INT64_MIN : -(int64_t)magnitude;
    }
    if (magnitude > INT64_MAX)
        fail("enum member value is out of range");
    return (int64_t)magnitude;
}

uint64_t parser_enum_member_value(Parser *p, int backing, int has_previous,
                                        uint64_t previous) {
    unsigned bits = (unsigned[]){8, 16, 32, 64, 8, 16, 32, 64}[backing];
    int is_unsigned = backing >= ENUM_U8;
    if (take(p, "=")) {
        if (is_unsigned) {
            Token token = p->token;
            char *end;
            unsigned long long value;
            if (take(p, "-"))
                fail("unsigned enum member values cannot be negative");
            if (token.kind != NUMBER || strpbrk(token.text, ".eExX"))
                fail("enum member values must be integer literals");
            errno = 0;
            value = strtoull(token.text, &end, 10);
            if (errno == ERANGE || *end)
                fail("enum member value is out of range");
            advance(p);
            if (bits < 64 && value > (UINT64_C(1) << bits) - 1)
                fail("enum member value does not fit its backing type");
            return (uint64_t)value;
        } else {
            int64_t value = enum_signed_value(p);
            int64_t minimum = bits == 64 ? INT64_MIN :
                              -(int64_t)(UINT64_C(1) << (bits - 1));
            int64_t maximum = bits == 64 ? INT64_MAX :
                              (int64_t)((UINT64_C(1) << (bits - 1)) - 1);
            if (value < minimum || value > maximum)
                fail("enum member value does not fit its backing type");
            return (uint64_t)value;
        }
    }
    if (!has_previous)
        return 0;
    if (is_unsigned) {
        uint64_t maximum = bits == 64 ? UINT64_MAX : (UINT64_C(1) << bits) - 1;
        if (previous == maximum)
            fail("automatic enum member value overflows its backing type");
        return previous + 1;
    }
    int64_t value = (int64_t)previous;
    int64_t maximum = bits == 64 ? INT64_MAX :
                      (int64_t)((UINT64_C(1) << (bits - 1)) - 1);
    if (value == maximum)
        fail("automatic enum member value overflows its backing type");
    return (uint64_t)(value + 1);
}

