#include "source_format.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* Never rewrite token interiors. Match the lexer's non-nesting comments
   and escaped quotes. Templates are opaque, including their expressions. */
static int layout(const char *text, char *out, size_t *size) {
    size_t used = 0, depth = 0;
    char quote = 0;
    int block = 0;
    for (const char *line = text; *line;) {
        const char *end = strchr(line, '\n');
        const char *next = end ? end + 1 : line + strlen(line);
        if (!end) end = next;
        if (end > line && end[-1] == '\r') --end;
        const char *start = line;
        while (start < end && (*start == ' ' || *start == '\t')) ++start;
        int directive = !quote && !block && start < end && *start == '#';
        int keep = block || quote || directive ||
            (line == text && !strncmp(line, "\xef\xbb\xbf", 3));
        size_t indent = depth;
        if (indent && start < end && *start == '}') --indent;
        int tail = 0;
        for (const char *p = start; !directive && p < end; ++p) {
            if (block) {
                if (*p == '*' && p+1 < end && p[1] == '/') { ++p; block = 0; }
            } else if (quote) {
                if (*p == '\\' && p+1 < end) ++p;
                else if (*p == quote) quote = 0;
            } else if (*p == '/' && p+1 < end && p[1] == '/') {
                tail = 1;
                break;
            } else if (*p == '/' && p+1 < end && p[1] == '*') {
                block = 1;
                ++p;
            } else if (*p == '"' || *p == '\'' || *p == '`') quote = *p;
            else if (*p == '{') ++depth;
            else if (*p == '}' && depth) --depth;
        }
        const char *stop = end;
        if (keep) start = line;
        else if (!tail && !block && !quote)
            while (stop > start && (stop[-1] == ' ' || stop[-1] == '\t')) --stop;
        size_t pad = keep || start == stop ? 0 : indent * 4;
        size_t span = (size_t)(stop-start), newline = (size_t)(next-end);
        if (pad > SIZE_MAX-used || span+newline >= SIZE_MAX-used-pad) return 0;
        if (out) {
            memset(out+used, ' ', pad);
            memcpy(out+used+pad, start, span);
            memcpy(out+used+pad+span, end, newline);
        }
        used += pad+span+newline;
        line = next;
    }
    *size = used;
    return !block && !quote;
}

char *meo_format_source(const char *text) {
    size_t size;
    if (!text || !layout(text, NULL, &size)) return NULL;
    char *out = malloc(size+1);
    if (out) {
        layout(text, out, &size);
        out[size] = 0;
    }
    return out;
}
