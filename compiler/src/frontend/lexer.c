#include "parser_internal.h"
#include "identifier_digits.h"
#include <ctype.h>
#include <string.h>

static const char *slice(const char *start, size_t length) {
    char *copy = allocate(length + 1);
    memcpy(copy, start, length);
    return copy;
}

/* Both callers validate the complete UTF-8 input before scanning names. */
static unsigned scalar_width(unsigned char lead) {
    return lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
}

static int decimal_start(const unsigned char *s) {
    unsigned width = scalar_width(*s);
    uint32_t scalar = *s & (0x7f >> width);
    for (unsigned i = 1; i < width; ++i)
        scalar = (scalar << 6) | (s[i] & 63);
    size_t lo = 0, hi = sizeof decimal_starts / sizeof *decimal_starts;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (scalar < decimal_starts[mid]) hi = mid;
        else if (scalar - decimal_starts[mid] < 10) return 1;
        else lo = mid + 1;
    }
    return 0;
}

const char *identifier_end(const char *start) {
    const unsigned char *s = (const unsigned char *)start;
    if (*s >= 128 ? decimal_start(s) : !(*s == '_' || isalpha(*s))) return start;
    do ++s; while (*s == '_' || *s >= 128 || isalnum(*s));
    return (const char *)s;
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

static SourceRange spelling(Parser *p, const char *start, const char *end) {
    return (SourceRange){p->file, p->base_offset + (size_t)(start - p->base),
                        p->base_offset + (size_t)(end - p->base)};
}

/* Longest match and binary binding power share one punctuation grammar.
   Zero precedence covers delimiters, assignments and prefix-only tokens. */
typedef struct { int width, level; } Operator;

static Operator punctuation(const char *s) {
    switch (*s) {
    case '?':
        if (s[1] == '?') return s[2] == '=' ? (Operator){3, 0} : (Operator){2, COALESCE_PRECEDENCE};
        return (Operator){s[1] == '.' ? 2 : 1, 0};
    case '=': case '!':
        if (s[1] == '=') return (Operator){2, 7};
        return (Operator){*s == '=' && s[1] == '>' ? 2 : 1, 0};
    case '<': case '>': return (Operator){s[1] == '=' ? 2 : 1, 8};
    case '|': return s[1] == '|' ? (Operator){2, 2} : (Operator){1, 4};
    case '&': return s[1] == '&' ? (Operator){2, 3} : (Operator){1, 6};
    case '^': return (Operator){1, 5};
    case '+': case '-': return (Operator){1, 9};
    case '*': case '/': case '%': return (Operator){1, 10};
    case ':': return (Operator){1, 0};
    default: return (Operator){*s && strchr("{}[](),;.~", *s), 0};
    }
}

int infix_precedence(const char *s) {
    if (equal(s, "as") || equal(s, "is")) return 8;
    return punctuation(s).level;
}

static const char *scan_literal(Parser *p, const char *s, Kind *kind) {
    if (isdigit((unsigned char)*s)) {
        *kind = NUMBER;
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
        *kind = CHARACTER;
        s++;
        if (!*s || *s == '\n' || *s == '\r' || *s == '\'')
            fail("character literal must contain exactly one Unicode scalar");
        if (*s == '\\') {
            s++;
            if (!*s || !strchr("nrt\\'", *s))
                fail("invalid character escape");
            s++;
        } else {
            /* The source registry already checked the complete scalar. */
            s += scalar_width((unsigned char)*s);
        }
        if (*s != '\'')
            fail("character literal must contain exactly one Unicode scalar");
        s++;
    } else {
        char quote = *s++;
        *kind = quote == '"' ? STRING : TEMPLATE;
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
    }
    return s;
}

void advance(Parser *p) {
    const char *s = p->rest, *start;
    if (!p->file) {
        /* Standalone manifest, provider and in-memory parser inputs. */
        locate((Token){END, "", p->line, p->path});
        p->file = source_register(p->path, s);
        p->base = s;
        if (p->unit) p->unit->file = p->file;
    }
    p->previous_end = p->token.range.end;
    Kind kind;
    for (;;) {
        while (isspace((unsigned char)*s))
            p->line += *s++ == '\n';
        locate((Token){.kind = END, .line = p->line, .path = p->path,
                       .range = spelling(p, s, s)});
        if (strncmp(s, "//", 2) == 0) {
            start = s;
            while (*s && *s != '\n')
                s++;
            source_comment(spelling(p, start, *s == '\n' && s[-1] == '\r' ? s - 1 : s));
        } else if (strncmp(s, "/*", 2) == 0) {
            start = s;
            const char *end = strstr(s + 2, "*/");
            if (!end)
                fail("unterminated block comment");
            while (s < end)
                p->line += *s++ == '\n';
            s += 2;
            source_comment(spelling(p, start, s));
        } else {
            break;
        }
    }
    start = s;
    if (!*s) {
        kind = END;
    } else if ((s = identifier_end(start)) != start) {
        kind = NAME;
    } else if ((unsigned char)*s >= 128) {
        size_t width = scalar_width((unsigned char)*s);
        locate((Token){.line = p->line, .path = p->path, .range = spelling(p, s, s + width)});
        fail("identifier cannot begin with a decimal digit");
        return;
    } else if (isdigit((unsigned char)*s) || *s == '\'' || *s == '"' || *s == 96) {
        s = scan_literal(p, s, &kind);
    } else {
        kind = SYMBOL;
        Operator op = punctuation(s);
        if (!op.width)
            fail("unexpected source byte 0x%02x", (unsigned char)*s);
        s += op.width;
    }
    p->token = (Token){kind, slice(start, (size_t)(s - start)), vo4_context->line, p->path, p->unit};
    p->token.range = spelling(p, start, s);
    p->rest = s;
    locate(p->token);
}
