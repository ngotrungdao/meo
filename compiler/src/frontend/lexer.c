#include "parser_internal.h"
#include "source_identifier.h"
#include "lexer_vocabulary.h"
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

const char *identifier_end(const char *start) {
    return meo_identifier_end(start);
}

int valid_utf8(const unsigned char *s) {
    return meo_source_utf8(s);
}

static SourceRange spelling(Parser *p, const char *start, const char *end) {
    return (SourceRange){p->file, p->base_offset + (size_t)(start - p->base),
                        p->base_offset + (size_t)(end - p->base)};
}

/* Longest match and binary binding power share one punctuation grammar.
   Zero precedence covers delimiters, assignments and prefix-only tokens. */
typedef struct { int width, level; } Operator;

static Operator punctuation(const char *s) {
    /* Match the longest spelling regardless of table order. */
    Operator best = {0, 0};
#define MATCH(word, power) \
    if (word[0] == *s && (int)sizeof(word) - 1 > best.width && \
        !strncmp(s, word, sizeof(word) - 1)) best = (Operator){sizeof(word) - 1, power};
    MEO_VOCABULARY_OPERATORS(MATCH)
    MEO_VOCABULARY_PUNCTUATION(MATCH)
#undef MATCH
    return best;
}

const char *infix_shift(Parser *p) {
#define PAIR(word, level) if (p->token.text[0] == word[0] && !p->token.text[1] && *p->rest == word[1]) return word;
    MEO_VOCABULARY_SHIFTS(PAIR)
#undef PAIR
    return NULL;
}

int infix_precedence(const char *s) {
    if (equal(s, "as") || equal(s, "is")) return 8;
#define POWER(word, power) if (equal(s, word)) return power;
    MEO_VOCABULARY_SHIFTS(POWER)
#undef POWER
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
static const char *number_text(Parser *p, const char *s, const char *end, unsigned base) {
    if (base) {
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

static const char *scan_literal(Parser *p, const char *s, Kind *kind, unsigned *radix) {
    if (isdigit((unsigned char)*s)) {
        *kind = NUMBER;
        if (*s == '0' && s[1]) {
#define RADIX(prefix, base, chars) if (strchr(prefix, s[1])) *radix = base;
            MEO_RADICES(RADIX)
#undef RADIX
        }
        if (*radix) {
            unsigned base = *radix;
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
    unsigned radix = 0;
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
        s = scan_literal(p, s, &kind, &radix);
    } else {
        kind = SYMBOL;
        Operator op = punctuation(s);
        if (!op.width)
            lex_fail(p, "unexpected source byte 0x%02x", (unsigned char)*s);
        s += op.width;
    }
    p->token = (Token){kind, kind == NUMBER ? number_text(p, start, s, radix) : slice(start, (size_t)(s - start)), meo_context->line, p->path, p->unit};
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
