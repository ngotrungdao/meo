#include "lsp_documents.h"
#include "../common/package_build_internal.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

struct MeoLspDocument {
    char *uri;
    char *path;
    char *text;
    size_t length;
    long long version;
    struct MeoLspDocument *next;
};

struct MeoLspDocuments {
    MeoLspDocument *head;
};

static int same_path(const char *a, const char *b) {
#ifdef _WIN32
    return !_stricmp(a, b);
#else
    return !strcmp(a, b);
#endif
}

int meo_lsp_path_equal(const char *a, const char *b) {
    return a && b && same_path(a, b);
}

static char *copy_text(const char *text) {
    if (!text) return NULL;
    size_t length = strlen(text) + 1;
    char *copy = malloc(length);
    if (copy) memcpy(copy, text, length);
    return copy;
}

static char *document_path(const char *uri) {
    char *decoded = meo_lsp_path_from_uri(uri);
    if (!decoded)
        return NULL;
    PackagePath *path = package_path_from_utf8(decoded);
    PackagePath *canonical = path ? package_canonical(path, 0) : NULL;
    free(path);
    if (canonical) {
        char *result = package_path_to_utf8(canonical);
        free(canonical);
        free(decoded);
        return result;
    }
    return decoded;
}

MeoLspDocuments *meo_lsp_documents_create(void) {
    return calloc(1, sizeof(MeoLspDocuments));
}

void meo_lsp_documents_destroy(MeoLspDocuments *documents) {
    if (!documents) return;
    MeoLspDocument *document = documents->head;
    while (document) {
        MeoLspDocument *next = document->next;
        free(document->uri);
        free(document->path);
        free(document->text);
        free(document);
        document = next;
    }
    free(documents);
}

MeoLspDocument *meo_lsp_documents_find_uri(MeoLspDocuments *documents,
                                           const char *uri) {
    if (!documents || !uri) return NULL;
    for (MeoLspDocument *document = documents->head; document;
         document = document->next)
        if (!strcmp(document->uri, uri))
            return document;
    return NULL;
}

MeoLspDocument *meo_lsp_documents_find_path(MeoLspDocuments *documents,
                                            const char *path) {
    if (!documents || !path) return NULL;
    for (MeoLspDocument *document = documents->head; document;
         document = document->next)
        if (same_path(document->path, path))
            return document;
    return NULL;
}

MeoLspDocument *meo_lsp_documents_open(MeoLspDocuments *documents,
                                       const char *uri, const char *text,
                                       long long version) {
    if (!documents || !uri || !text) return NULL;
    MeoLspDocument *document = meo_lsp_documents_find_uri(documents, uri);
    char *uri_copy = copy_text(uri);
    char *text_copy = copy_text(text);
    char *path = document_path(uri);
    if (!uri_copy || !text_copy || !path) {
        free(uri_copy);
        free(text_copy);
        free(path);
        return NULL;
    }
    if (!document) {
        document = calloc(1, sizeof(*document));
        if (!document) {
            free(uri_copy);
            free(text_copy);
            free(path);
            return NULL;
        }
        document->next = documents->head;
        documents->head = document;
    } else {
        free(document->uri);
        free(document->path);
        free(document->text);
    }
    document->uri = uri_copy;
    document->path = path;
    document->text = text_copy;
    document->length = strlen(text);
    document->version = version;
    return document;
}

MeoLspDocument *meo_lsp_documents_change(MeoLspDocuments *documents,
                                         const char *uri, const char *text,
                                         long long version) {
    if (!documents || !uri || !text) return NULL;
    MeoLspDocument *document = meo_lsp_documents_find_uri(documents, uri);
    if (!document) return NULL;
    char *copy = copy_text(text);
    if (!copy) return NULL;
    free(document->text);
    document->text = copy;
    document->length = strlen(text);
    document->version = version;
    return document;
}

int meo_lsp_documents_replace_text(MeoLspDocuments *documents, const char *uri,
                                   const char *text) {
    if (!documents || !uri || !text) return 0;
    MeoLspDocument *document = meo_lsp_documents_find_uri(documents, uri);
    if (!document) return 0;
    char *copy = copy_text(text);
    if (!copy) return 0;
    free(document->text);
    document->text = copy;
    document->length = strlen(text);
    return 1;
}

int meo_lsp_documents_close(MeoLspDocuments *documents, const char *uri,
                            long long *last_version) {
    if (!documents || !uri) return 0;
    MeoLspDocument **link = &documents->head;
    while (*link) {
        MeoLspDocument *document = *link;
        if (!strcmp(document->uri, uri)) {
            if (last_version) *last_version = document->version;
            *link = document->next;
            free(document->uri);
            free(document->path);
            free(document->text);
            free(document);
            return 1;
        }
        link = &document->next;
    }
    return 0;
}

const char *meo_lsp_document_uri(const MeoLspDocument *document) {
    return document ? document->uri : NULL;
}

const char *meo_lsp_document_path(const MeoLspDocument *document) {
    return document ? document->path : NULL;
}

const char *meo_lsp_document_text(const MeoLspDocument *document) {
    return document ? document->text : NULL;
}

size_t meo_lsp_document_length(const MeoLspDocument *document) {
    return document ? document->length : 0;
}

long long meo_lsp_document_version(const MeoLspDocument *document) {
    return document ? document->version : 0;
}

MeoLspDocument *meo_lsp_documents_first(MeoLspDocuments *documents) {
    return documents ? documents->head : NULL;
}

MeoLspDocument *meo_lsp_document_next(MeoLspDocument *document) {
    return document ? document->next : NULL;
}

char *meo_lsp_path_from_uri(const char *uri) {
    if (!uri || strncmp(uri, "file:", 5))
        return NULL;
    const char *cursor = uri + 5;
    if (!strncmp(cursor, "//", 2)) {
        cursor += 2;
        if (!strncmp(cursor, "localhost", 9) &&
            (cursor[9] == '/' || cursor[9] == '\0'))
            cursor += 9;
    }
    size_t length = strlen(cursor);
    char *decoded = malloc(length + 1);
    if (!decoded) return NULL;
    size_t used = 0;
    for (size_t i = 0; i < length; ++i) {
        if (cursor[i] == '%' && i + 2 < length &&
            isxdigit((unsigned char)cursor[i + 1]) &&
            isxdigit((unsigned char)cursor[i + 2])) {
            int high = isdigit((unsigned char)cursor[i + 1]) ?
                cursor[i + 1] - '0' : tolower((unsigned char)cursor[i + 1]) - 'a' + 10;
            int low = isdigit((unsigned char)cursor[i + 2]) ?
                cursor[i + 2] - '0' : tolower((unsigned char)cursor[i + 2]) - 'a' + 10;
            decoded[used++] = (char)((high << 4) | low);
            i += 2;
        } else {
            decoded[used++] = cursor[i];
        }
    }
    decoded[used] = '\0';
#ifdef _WIN32
    if (decoded[0] == '/' && isalpha((unsigned char)decoded[1]) && decoded[2] == ':') {
        memmove(decoded, decoded + 1, strlen(decoded));
    }
#endif
    return decoded;
}

static int uri_unreserved(unsigned char c) {
    return isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~' || c == '/';
}

char *meo_lsp_uri_from_path(const char *path) {
    if (!path) return NULL;
    size_t length = strlen(path);
    size_t needed = length * 3 + 16;
    char *result = malloc(needed + 1);
    if (!result) return NULL;
    size_t used = 0;
    memcpy(result, "file://", 7);
    used = 7;
    int windows_drive = length >= 2 && isalpha((unsigned char)path[0]) && path[1] == ':';
    if (windows_drive) {
        result[used++] = '/';
    } else if (length && path[0] == '/') {
        /* file:// + /path is already file:///path. */
    } else {
        result[used++] = '/';
    }
    static const char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)path[i];
        if (c == '\\') c = '/';
        if (uri_unreserved(c) || (windows_drive && i == 1 && c == ':'))
            result[used++] = (char)c;
        else {
            result[used++] = '%';
            result[used++] = hex[c >> 4];
            result[used++] = hex[c & 15];
        }
    }
    result[used] = '\0';
    return result;
}

void meo_lsp_utf16_position(const char *text, size_t length, size_t byte_offset,
                            long long *line, long long *character) {
    if (byte_offset > length)
        byte_offset = length;
    size_t position = 0;
    long long current_line = 0, units = 0;
    while (position < byte_offset) {
        unsigned char c = (unsigned char)text[position];
        if (c == '\n') {
            ++current_line;
            units = 0;
            ++position;
            continue;
        }
        unsigned codepoint = c;
        size_t bytes = 1;
        if (c >= 0xF0 && position + 3 < byte_offset) {
            codepoint = ((unsigned)(c & 7) << 18) |
                ((unsigned)((unsigned char)text[position + 1] & 63) << 12) |
                ((unsigned)((unsigned char)text[position + 2] & 63) << 6) |
                (unsigned)((unsigned char)text[position + 3] & 63);
            bytes = 4;
        } else if (c >= 0xE0 && position + 2 < byte_offset) {
            codepoint = ((unsigned)(c & 15) << 12) |
                ((unsigned)((unsigned char)text[position + 1] & 63) << 6) |
                (unsigned)((unsigned char)text[position + 2] & 63);
            bytes = 3;
        } else if (c >= 0xC0 && position + 1 < byte_offset) {
            codepoint = ((unsigned)(c & 31) << 6) |
                (unsigned)((unsigned char)text[position + 1] & 63);
            bytes = 2;
        }
        units += codepoint > 0xFFFF ? 2 : 1;
        position += bytes;
    }
    if (line) *line = current_line;
    if (character) *character = units;
}

int meo_lsp_offset_from_position(const char *text, size_t length,
                                 long long line, long long character,
                                 size_t *byte_offset) {
    if (!text || !byte_offset || line < 0 || character < 0)
        return 0;
    size_t position = 0;
    long long current_line = 0;
    while (current_line < line && position < length) {
        if (text[position++] == '\n')
            ++current_line;
    }
    if (current_line != line)
        return 0;
    long long units = 0;
    while (position < length && text[position] != '\n') {
        if (units >= character) {
            *byte_offset = position;
            return 1;
        }
        unsigned char c = (unsigned char)text[position];
        unsigned codepoint = c;
        size_t bytes = 1;
        if (c >= 0xF0 && position + 3 < length) {
            codepoint = ((unsigned)(c & 7) << 18) |
                ((unsigned)((unsigned char)text[position + 1] & 63) << 12) |
                ((unsigned)((unsigned char)text[position + 2] & 63) << 6) |
                (unsigned)((unsigned char)text[position + 3] & 63);
            bytes = 4;
        } else if (c >= 0xE0 && position + 2 < length) {
            codepoint = ((unsigned)(c & 15) << 12) |
                ((unsigned)((unsigned char)text[position + 1] & 63) << 6) |
                (unsigned)((unsigned char)text[position + 2] & 63);
            bytes = 3;
        } else if (c >= 0xC0 && position + 1 < length) {
            codepoint = ((unsigned)(c & 31) << 6) |
                (unsigned)((unsigned char)text[position + 1] & 63);
            bytes = 2;
        }
        long long next = units + (codepoint > 0xFFFF ? 2 : 1);
        if (next > character) {
            *byte_offset = position;
            return 1;
        }
        units = next;
        position += bytes;
    }
    if (units < character) {
        *byte_offset = position;
        return 1;
    }
    *byte_offset = position;
    return 1;
}
