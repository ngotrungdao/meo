#include "compiler_internal.h"
#include <ctype.h>
#include <string.h>

static const char *slice(const char *start, size_t length) {
    char *copy = allocate(length + 1);
    memcpy(copy, start, length);
    return copy;
}

static int name_start(unsigned char byte) {
    return byte == '_' || isalpha(byte) || byte >= 128;
}

int valid_utf8(const unsigned char *s) {
    while (*s) {
        unsigned lead = *s++, count, minimum;
        uint32_t scalar;
        if (lead < 128)
            continue;
        if (lead >= 0xc2 && lead <= 0xdf) {
            count = 1; scalar = lead & 31; minimum = 128;
        } else if (lead >= 0xe0 && lead <= 0xef) {
            count = 2; scalar = lead & 15; minimum = 2048;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            count = 3; scalar = lead & 7; minimum = 65536;
        } else {
            return 0;
        }
        while (count--) {
            if ((*s & 0xc0) != 0x80)
                return 0;
            scalar = (scalar << 6) | (*s++ & 63);
        }
        if (scalar < minimum || scalar > 0x10ffff || (scalar >= 0xd800 && scalar <= 0xdfff))
            return 0;
    }
    return 1;
}

void advance(Parser *p) {
    const char *s = p->rest, *start;
    Kind kind;
    for (;;) {
        while (isspace((unsigned char)*s))
            p->line += *s++ == '\n';
        locate((Token){END, "", p->line, p->path});
        if (strncmp(s, "//", 2) == 0) {
            while (*s && *s != '\n')
                s++;
        } else if (strncmp(s, "/*", 2) == 0) {
            const char *end = strstr(s + 2, "*/");
            if (!end)
                fail("unterminated block comment");
            while (s < end)
                p->line += *s++ == '\n';
            s += 2;
        } else {
            break;
        }
    }
    start = s;
    if (!*s) {
        kind = END;
    } else if (name_start((unsigned char)*s)) {
        kind = NAME;
        while (name_start((unsigned char)*s) || isdigit((unsigned char)*s))
            s++;
    } else if (isdigit((unsigned char)*s)) {
        kind = NUMBER;
        while (isdigit((unsigned char)*s))
            s++;
        if (*s == '.') {
            s++;
            if (!isdigit((unsigned char)*s))
                fail("expected a digit after the decimal point");
            while (isdigit((unsigned char)*s))
                s++;
        }
        if (*s == 'e' || *s == 'E') {
            s++;
            if (*s == '+' || *s == '-')
                s++;
            if (!isdigit((unsigned char)*s))
                fail("expected an exponent");
            while (isdigit((unsigned char)*s))
                s++;
        }
    } else if (*s == '\'') {
        kind = CHARACTER;
        s++;
        if (!*s || *s == '\n' || *s == '\r' || *s == '\'')
            fail("character literal must contain exactly one Unicode scalar");
        if (*s == '\\') {
            s++;
            if (!*s || !strchr("nrt\\'", *s))
                fail("invalid character escape");
            s++;
        } else {
            const unsigned char *scalar = (const unsigned char *)s;
            size_t width = 0;
            if (*scalar < 0x80)
                width = 1;
            else if (*scalar >= 0xc2 && *scalar <= 0xdf)
                width = 2;
            else if (*scalar >= 0xe0 && *scalar <= 0xef)
                width = 3;
            else if (*scalar >= 0xf0 && *scalar <= 0xf4)
                width = 4;
            else
                fail("character literal is not valid UTF-8");
            for (size_t i = 1; i < width; ++i)
                if ((scalar[i] & 0xc0) != 0x80)
                    fail("character literal is not valid UTF-8");
            char encoded[5] = {0};
            memcpy(encoded, scalar, width);
            if (!valid_utf8((const unsigned char *)encoded))
                fail("character literal is not a Unicode scalar");
            s += width;
        }
        if (*s != '\'')
            fail("character literal must contain exactly one Unicode scalar");
        s++;
    } else if (*s == '"' || *s == 96) {
        char quote = *s++;
        kind = quote == '"' ? STRING : TEMPLATE;
        while (*s && *s != quote) {
            if (quote == '"' && *s == '\n')
                fail("unterminated string");
            if (*s == '\\' && s[1])
                s++;
            p->line += *s++ == '\n';
        }
        if (!*s)
            fail("unterminated string");
        s++;
    } else if (*s == '?' && s[1] == '?' && s[2] == '=') {
        kind = SYMBOL;
        s += 3;
    } else if ((strchr("=!<>", *s) && s[1] == '=') ||
               (*s == '=' && s[1] == '>') ||
               (*s == '?' && (s[1] == '.' || s[1] == '?')) ||
               (*s == '&' && s[1] == '&') || (*s == '|' && s[1] == '|')) {
        kind = SYMBOL;
        s += 2;
    } else if (strchr("{}[](),;=+-%:<>.?|&^~!", *s)) {
        kind = SYMBOL;
        s++;
    } else {
        fail("unexpected source byte 0x%02x", (unsigned char)*s);
        return;
    }
    p->token = (Token){kind, slice(start, (size_t)(s - start)), line, p->path, p->unit};
    p->rest = s;
}
