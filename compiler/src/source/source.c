#include "core/compiler_internal.h"

/* Borrow immutable input for the duration of the build. The arena owns the
   identity, line table and trivia. Never merge files by their display path. */
SourceFile *source_register(const char *path, const char *text) {
    if (!text || !valid_utf8((const unsigned char *)text))
        fail("source must be valid UTF-8");
    SourceFile *file = allocate(sizeof *file);
    file->path = path;
    file->text = text;
    file->line_count = 1;
    const char *end = text;
    while (*end)
        file->line_count += *end++ == '\n';
    file->length = (size_t)(end - text);
    if (file->line_count > SIZE_MAX / sizeof(size_t))
        fail("source line index too large");
    file->lines = allocate(file->line_count * sizeof(size_t));
    size_t line = 0;
    file->lines[0] = 0;
    for (size_t i = 0; i < file->length; ++i)
        if (text[i] == '\n')
            file->lines[++line] = i + 1;
    file->next = meo_context->sources;
    meo_context->sources = file;
    return file;
}

/* Lookahead, header discovery and generic replay can scan the same comment.
   Preserve source order even when parsing a substitution after lookahead. */
void source_comment(SourceRange range) {
    SourceFile *file = range.file;
    SourceComment **slot = &file->comments;
    if (file->last_comment) {
        if (file->last_comment->range.begin == range.begin) return;
        if (file->last_comment->range.begin < range.begin)
            slot = &file->last_comment->next;
    }
    while (*slot && (*slot)->range.begin < range.begin)
        slot = &(*slot)->next;
    if (*slot && (*slot)->range.begin == range.begin) {
        file->last_comment = *slot;
        return;
    }
    SourceComment *entry = allocate(sizeof *entry);
    entry->range = range;
    entry->next = *slot;
    *slot = file->last_comment = entry;
}

static size_t line_end(const SourceFile *file, size_t line) {
    if (line + 1 == file->line_count)
        return file->length;
    size_t end = file->lines[line + 1] - 1;
    if (end > file->lines[line] && file->text[end - 1] == '\r')
        --end;
    return end;
}

/* Both directions use exactly the same scalar boundaries. Display columns
   count scalars with four-column tab stops, independent of font or locale. */
static int convert(const SourceFile *file, size_t line, SourceEncoding encoding,
                   size_t target, int by_column, size_t *result) {
    if (line >= file->line_count || (unsigned)encoding > SOURCE_DISPLAY)
        return 0;
    size_t end = line_end(file, line);
    size_t offset = file->lines[line], column = 0;
    while ((by_column ? column : offset) < target) {
        if (offset == end)
            return 0;
        unsigned char lead = file->text[offset];
        size_t width = lead < 128 ? 1 : lead < 224 ? 2 : lead < 240 ? 3 : 4;
        size_t step = 1;
        if (encoding == SOURCE_UTF8) step = width;
        if (encoding == SOURCE_UTF16 && width == 4) step = 2;
        if (encoding == SOURCE_DISPLAY && lead == '\t') step = 4 - column % 4;
        if (step > SIZE_MAX - column)
            return 0;
        column += step;
        offset += width;
    }
    if ((by_column ? column : offset) != target)
        return 0;
    *result = by_column ? offset : column;
    return 1;
}

int source_position(const SourceFile *file, size_t offset, SourceEncoding encoding, SourcePosition *out) {
    if (!file || !out || offset > file->length)
        return 0;
    size_t line = 0, high = file->line_count;
    while (line + 1 < high) {
        size_t mid = line + (high - line) / 2;
        if (file->lines[mid] <= offset) line = mid;
        else high = mid;
    }
    size_t column;
    if (!convert(file, line, encoding, offset, 0, &column))
        return 0;
    *out = (SourcePosition){line, column};
    return 1;
}

int source_offset(const SourceFile *file, SourcePosition position, SourceEncoding encoding, size_t *out) {
    return file && out && convert(file, position.line, encoding, position.column, 1, out);
}
