#include "parser_internal.h"
#include "identifier_digits.h"
#include <ctype.h>
#include <string.h>
#include <setjmp.h>

/* Header lookahead defers lexical errors to ordinary parsing. Fatal arena
   failures still unwind through the compiler boundary. */
#define lex_fail(p, ...) do { \
    if ((p)->lexical_boundary) longjmp(*(jmp_buf *)(p)->lexical_boundary, 1); \
    fail(__VA_ARGS__); \
} while (0)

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

static unsigned digit_value(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 16;
}

static const char *digits(Parser *p, const char *s, unsigned base) {
    if (digit_value(*s) >= base) lex_fail(p, "expected a base-%u digit", base);
    do {
        ++s;
        if (*s == '_') {
            if (digit_value(s[1]) >= base) {
                locate((Token){.line = p->line, .path = p->path, .range = spelling(p, s, s + 1)});
                lex_fail(p, "numeric separator must be between base-%u digits", base);
            }
            ++s;
        }
    } while (digit_value(*s) < base);
    return s;
}

// Keep the file range intact. All numeric consumers use decimal text.
static const char *number_text(Parser *p, const char *s, const char *end) {
    if (*s == '0' && end - s >= 3 && strchr("xXbB", s[1])) {
        unsigned base = s[1] == 'x' || s[1] == 'X' ? 16 : 2;
        uint64_t value = 0;
        for (s += 2; s < end; ++s) {
            if (*s == '_') continue;
            unsigned digit = digit_value(*s);
            if (value > (UINT64_MAX - digit) / base)
                lex_fail(p, "integer literal exceeds uint64 range");
            value = value * base + digit;
        }
        char text[21];
        size_t i = sizeof text;
        do { text[--i] = (char)('0' + value % 10); value /= 10; } while (value);
        return slice(text + i, sizeof text - i);
    }
    if (!memchr(s, '_', (size_t)(end - s))) return slice(s, (size_t)(end - s));
    char *out = allocate((size_t)(end - s) + 1);
    size_t i = 0;
    for (; s < end; ++s) if (*s != '_') out[i++] = *s;
    out[i] = 0;
    return out;
}

static const char *scan_literal(Parser *p, const char *s, Kind *kind) {
    if (isdigit((unsigned char)*s)) {
        *kind = NUMBER;
        if (*s == '0' && s[1] && strchr("xXbB", s[1])) {
            unsigned base = s[1] == 'x' || s[1] == 'X' ? 16 : 2;
            s = digits(p, s + 2, base);
            if (isalnum((unsigned char)*s) || *s == '.') lex_fail(p, "invalid base-%u integer literal", base);
            return s;
        }
        s = digits(p, s, 10);
        if (*s == '.') {
            ++s;
            if (!isdigit((unsigned char)*s)) lex_fail(p, "expected a digit after the decimal point");
            s = digits(p, s, 10);
        }
        if (*s == 'e' || *s == 'E') {
            ++s;
            if (*s == '+' || *s == '-') ++s;
            if (!isdigit((unsigned char)*s)) lex_fail(p, "expected an exponent");
            s = digits(p, s, 10);
        }
    } else if (*s == '\'') {
        *kind = CHARACTER;
        s++;
        if (!*s || *s == '\n' || *s == '\r' || *s == '\'')
            lex_fail(p, "character literal must contain exactly one Unicode scalar");
        if (*s == '\\') {
            s++;
            if (!*s || !strchr("nrt\\'", *s))
                lex_fail(p, "invalid character escape");
            s++;
        } else {
            /* The source registry already checked the complete scalar. */
            s += scalar_width((unsigned char)*s);
        }
        if (*s != '\'')
            lex_fail(p, "character literal must contain exactly one Unicode scalar");
        s++;
    } else {
        char quote = *s++;
        *kind = quote == '"' ? STRING : TEMPLATE;
        while (*s && *s != quote) {
            if (quote == '"' && *s == '\n')
                lex_fail(p, "unterminated string");
            if (*s == '\\' && s[1])
                s++;
            p->line += *s++ == '\n';
        }
        if (!*s)
            lex_fail(p, "unterminated string");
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
                lex_fail(p, "unterminated block comment");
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
        lex_fail(p, "identifier cannot begin with a decimal digit");
        return;
    } else if (isdigit((unsigned char)*s) || *s == '\'' || *s == '"' || *s == 96) {
        s = scan_literal(p, s, &kind);
    } else {
        kind = SYMBOL;
        Operator op = punctuation(s);
        if (!op.width)
            lex_fail(p, "unexpected source byte 0x%02x", (unsigned char)*s);
        s += op.width;
    }
    p->token = (Token){kind, kind == NUMBER ? number_text(p, start, s) : slice(start, (size_t)(s - start)), meo_context->line, p->path, p->unit};
    p->token.range = spelling(p, start, s);
    p->rest = s;
    locate(p->token);
}

/* The parser copy may be abandoned after a lexical error. Never collect a
   diagnostic or retain this stack checkpoint in the real parser. */
int advance_header(Parser *p) {
    jmp_buf boundary;
    void *previous = p->lexical_boundary;
    p->lexical_boundary = &boundary;
    if (setjmp(boundary)) {
        p->lexical_boundary = previous;
        return 0;
    }
    advance(p);
    p->lexical_boundary = previous;
    return 1;
}
