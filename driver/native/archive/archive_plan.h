#ifndef MEO_ARCHIVE_PLAN_H
#define MEO_ARCHIVE_PLAN_H
#include "archive_view.h"
#include "../../common/native_internal.h"
#include <stdlib.h>

/* Only expanded inputs use these budgets. A conventional native archive
   goes directly to its original target reader. Keep index and object
   limits independent of the width of offsets in the source archive. */
enum { AR_LEVELS = 16, AR_MEMBERS = 4096, AR_SYMBOLS = 8192,
       AR_BYTES = 64 * 1024 * 1024, AR_PATH = 4096 };

typedef struct {
    const unsigned char *data;
    size_t size;
} ArBytes;

typedef struct {
    const char *name;
    size_t header, leaf;
} ArClaim;

typedef struct {
    ArBytes input, names;
    size_t cursor, header, select, expected;
    int thin, selected;
    ArClaim *claims;
    size_t count;
    char path[AR_PATH];
} ArLevel;

typedef struct {
    char *path;
    unsigned char *owned;
    size_t size;
} ArCapture;

typedef struct {
    ArLevel stack[AR_LEVELS];
    ArCapture captures[AR_MEMBERS];
    ArBytes leaves[AR_MEMBERS];
    size_t offsets[AR_MEMBERS], count, files, bytes, work, symbols;
} ArPlan;

/* The callback pins the archive directory. It returns a unique regular
   file with one link, transferring its buffer even on failure. */
typedef int (*ArRead)(void *, const char *, size_t, size_t, unsigned char **, size_t *);
typedef int (*ArCheck)(const unsigned char *, size_t, NativeSymbol *);

static inline int ar_magic(ArBytes b, int thin) {
    return b.size >= 8 && !memcmp(b.data, thin ? "!<thin>\n" : "!<arch>\n", 8);
}

static inline uint64_t ar_number(const unsigned char *p, size_t width, int little) {
    uint64_t n = 0;
    for (size_t i = 0; i < width; ++i)
        n = (n << 8) | p[little ? width - 1 - i : i];
    return n;
}

static inline int ar_label(const unsigned char *p, size_t len, const char *label) {
    size_t n = strlen(label);
    if (n > len || memcmp(p, label, n))
        return 0;
    while (n < len)
        if (p[n++])
            return 0;
    return 1;
}

static inline int ar_bsd_index(const unsigned char *p, size_t len) {
    if (ar_label(p, len, "__.SYMDEF_64") || ar_label(p, len, "__.SYMDEF_64 SORTED"))
        return 8;
    if (ar_label(p, len, "__.SYMDEF") || ar_label(p, len, "__.SYMDEF SORTED"))
        return 4;
    return 0;
}

/* Inspect only structural boundaries. The original target reader still
   diagnoses malformed, conventional archives and handles COFF's two maps. */
static inline int ar_extended(ArBytes b) {
    if (ar_magic(b, 1))
        return 1;
    if (!ar_magic(b, 0))
        return 0;
    size_t next, n;
    for (size_t pos = 8; pos < b.size; pos = next) {
        if (!ar_header_view(b.data, b.size, pos, 0, &n, &next))
            return 0;
        const unsigned char *p = b.data + pos, *obj = p + 60;
        if (!memcmp(p, "/SYM64/", 7))
            return 1;
        if (!memcmp(p, "#1/", 3)) {
            size_t extra;
            if (!ar_decimal(p + 3, 13, &extra) || extra > n)
                return 0;
            if (ar_bsd_index(obj, extra) == 8)
                return 1;
            obj += extra;
            n -= extra;
        }
        ArBytes payload = {obj, n};
        if (ar_magic(payload, 0) || ar_magic(payload, 1))
            return 1;
    }
    return 0;
}

/* Check large inputs before allocating a capture. Seek over opaque object
   bytes using 64-bit positions. Ordinary archives retain target limits.
   Expanded inputs outside this profile never reach a whole-file read. */
typedef int (*ArReadAt)(void *, uint64_t, unsigned char *, size_t);
static inline int ar_large_ordinary(void *context, uint64_t length, ArReadAt read_at) {
    unsigned char header[60], sample[32];
    if (!read_at(context, 0, sample, 8) || !memcmp(sample, "!<thin>\n", 8))
        return 0;
    if (memcmp(sample, "!<arch>\n", 8))
        return 1;
    uint64_t pos = 8;
    while (pos < length) {
        uint64_t next;
        size_t bytes, extra = 0;
        if (length - pos < 60 || !read_at(context, pos, header, 60) ||
            header[58] != 96 || header[59] != '\n' || !ar_decimal(header + 48, 10, &bytes) ||
            !ar_extent(length, pos, bytes, &next) || !memcmp(header, "/SYM64/", 7))
            return 0;
        if (!memcmp(header, "#1/", 3)) {
            if (!ar_decimal(header + 3, 13, &extra) || extra > bytes)
                return 0;
            if (pos == 8 && extra >= 12 &&
                (!read_at(context, pos + 60, sample, 12) || !memcmp(sample, "__.SYMDEF_64", 12)))
                return 0;
        }
        if (bytes - extra >= 8 && (!read_at(context, pos + 60 + extra, sample, 8) ||
            !memcmp(sample, "!<arch>\n", 8) || !memcmp(sample, "!<thin>\n", 8)))
            return 0;
        pos = next;
    }
    return 1;
}

static inline int ar_fill_index(ArPlan *plan, ArLevel *frame) {
    ArBytes b = frame->input;
    size_t n, pos, extra = 0;
    char label[17];
    if (!ar_header_view(b.data, b.size, 8, 0, &n, &pos))
        return 0;
    ar_name(b.data + 8, label);
    int bsd = !strncmp(label, "#1/", 3);
    const unsigned char *table = b.data + 68;
    if (bsd && (frame->thin || !ar_decimal(b.data + 11, 13, &extra) || extra > n))
        return 0;
    size_t width = bsd ? (size_t)ar_bsd_index(table, extra) :
                   !strcmp(label, "/") ? 4 : !strcmp(label, "/SYM64/") ? 8 : 0;
    table += extra;
    n -= extra;
    if (!width || n < width)
        return 0;
    uint64_t size = ar_number(table, width, bsd);
    size_t stride = bsd ? 2 * width : width;
    if (bsd && size % stride)
        return 0;
    uint64_t count = bsd ? size / stride : size;
    if (!count || count > AR_SYMBOLS - plan->symbols || count > (n - width) / stride)
        return 0;
    plan->symbols += (size_t)count;
    size_t cursor = width + stride * (size_t)count;
    if (bsd) {
        if (n - cursor < width)
            return 0;
        uint64_t chars = ar_number(table + cursor, width, 1);
        cursor += width;
        if (chars > n - cursor)
            return 0;
        n = cursor + (size_t)chars;
    }
    size_t start = cursor;
    frame->claims = calloc((size_t)count, sizeof(*frame->claims));
    if (!frame->claims)
        return 0;
    frame->count = (size_t)count;
    for (size_t i = 0; i < count; ++i) {
        const unsigned char *entry = table + width + i * stride;
        if (bsd) {
            uint64_t offset = ar_number(entry, width, 1);
            if (offset >= n - start || (offset && table[start + offset - 1]))
                return 0;
            cursor = start + (size_t)offset;
            entry += width;
        }
        uint64_t header = ar_number(entry, width, bsd);
        if (header < pos || header >= b.size || cursor >= n)
            return 0;
        const char *name = (const char *)table + cursor;
        const unsigned char *end = memchr(name, 0, n - cursor);
        if (!end || !*name || (size_t)(end - table) - cursor > 4096)
            return 0;
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(name, frame->claims[j].name))
                return 0;
        frame->claims[i] = (ArClaim){name, (size_t)header, SIZE_MAX};
        cursor = (size_t)(end - table) + 1;
    }
    if (!bsd && cursor != n && !((cursor & 1) && cursor + 1 == n &&
                                 (!table[cursor] || table[cursor] == '\n')))
        return 0;
    if (b.size - pos >= 60 && !memcmp(b.data + pos, "// ", 3)) {
        size_t offset = pos + 60;
        if (!ar_header_view(b.data, b.size, pos, 0, &n, &pos) || !n)
            return 0;
        frame->names = (ArBytes){b.data + offset, n};
    }
    if (frame->thin) {
        if (!frame->names.size || pos >= b.size || (b.size - pos) % 60 ||
            (b.size - pos) / 60 > AR_MEMBERS)
            return 0;
        size_t paths = 0;
        for (size_t i = 0; i < frame->names.size;) {
            const unsigned char *p = frame->names.data + i;
            if ((i & 1) && frame->names.size == i + 1 && (!*p || *p == '\n'))
                break;
            const unsigned char *end = memchr(p, '\n', frame->names.size - i);
            if (!end || end <= p + 1 || end[-1] != '/' || end - p > AR_PATH ||
                !ar_path(p, (size_t)(end - p - 1)) || ++paths > (b.size - pos) / 60)
                return 0;
            i += (size_t)(end - p) + 1;
        }
        for (size_t i = 0; i < count; ++i)
            if (frame->claims[i].header < pos || (frame->claims[i].header - pos) % 60)
                return 0;
    }
    frame->cursor = pos;
    return 1;
}

static inline int ar_reference(ArLevel *frame, const unsigned char *field, char *path, size_t *select) {
    char label[17];
    ar_name(field, label);
    if (label[0] != '/' || !label[1])
        return 0;
    char *colon = strchr(label, ':');
    if (colon) {
        *colon++ = 0;
        if (!ar_decimal((unsigned char *)colon, strlen(colon), select) || *select < 8)
            return 0;
    }
    size_t i;
    if (!ar_decimal((unsigned char *)label + 1, strlen(label + 1), &i) ||
        i >= frame->names.size || (i && frame->names.data[i - 1] != '\n'))
        return 0;
    const unsigned char *p = frame->names.data + i;
    const unsigned char *end = memchr(p, '\n', frame->names.size - i);
    if (!end || end <= p + 1 || end[-1] != '/' || memchr(p, 0, (size_t)(end - p)))
        return 0;
    size_t n = (size_t)(end - p - 1);
    const char *slash = strrchr(frame->path, '/');
    size_t dir = slash ? (size_t)(slash - frame->path + 1) : 0;
    if (n >= AR_PATH - dir)
        return 0;
    if (!ar_path(p, n))
        return 0;
    memcpy(path, frame->path, dir);
    memcpy(path + dir, p, n);
    path[dir + n] = 0;
    return 1;
}

/* Only distinct selected offsets can share an external container. */
static inline int ar_external(ArPlan *plan, const char *path, size_t select, size_t expected,
                              void *context, ArRead read_member, ArBytes *out) {
    for (size_t i = 0; i < plan->files; ++i) {
        ArCapture *input = &plan->captures[i];
        if (!strcmp(input->path, path)) {
            *out = (ArBytes){input->owned, input->size};
            return select && ar_magic(*out, 0);
        }
    }
    if (plan->files == AR_MEMBERS || !read_member || expected > AR_BYTES - plan->bytes)
        return 0;
    ArCapture *input = &plan->captures[plan->files++];
    input->path = malloc(strlen(path) + 1);
    if (!input->path)
        return 0;
    strcpy(input->path, path);
    if (!read_member(context, path, select ? 0 : expected, AR_BYTES - plan->bytes,
                     &input->owned, &input->size) || !input->owned || !input->size ||
        input->size > AR_BYTES - plan->bytes || (!select && input->size != expected))
        return 0;
    plan->bytes += input->size;
    *out = (ArBytes){input->owned, input->size};
    return 1;
}

static inline int ar_finish_level(ArLevel *child, ArLevel *parent) {
    if (child->select && !child->selected)
        return 0;
    size_t included = 0;
    for (size_t i = 0; i < child->count; ++i) {
        ArClaim *claim = &child->claims[i];
        if (child->select && claim->header != child->select)
            continue;
        if (claim->leaf == SIZE_MAX)
            return 0;
        ++included;
        if (!parent)
            continue;
        size_t j = 0;
        for (; j < parent->count; ++j) {
            ArClaim *outer = &parent->claims[j];
            if (outer->header == parent->header && !strcmp(claim->name, outer->name)) {
                outer->leaf = claim->leaf;
                break;
            }
        }
        if (j == parent->count)
            return 0;
    }
    if (parent)
        for (size_t j = 0; j < parent->count; ++j)
            if (parent->claims[j].header == parent->header && parent->claims[j].leaf == SIZE_MAX)
                return 0;
    return included != 0;
}

static inline int ar_walk(ArPlan *plan, void *context, ArRead read_member, size_t *depth) {
    ArLevel *level = plan->stack;
    if (!ar_fill_index(plan, level))
        return 0;
    while (1) {
        if (level->cursor == level->input.size) {
            if (!ar_finish_level(level, *depth ? level - 1 : NULL))
                return 0;
            if (!*depth)
                return plan->count != 0;
            free(level->claims);
            *level = (ArLevel){0};
            --level;
            --*depth;
            continue;
        }
        if (++plan->work > AR_MEMBERS)
            return 0;
        size_t size, select = 0;
        level->header = level->cursor;
        if (!ar_header_view(level->input.data, level->input.size, level->header,
                            level->thin, &size, &level->cursor) || !size)
            return 0;
        if (level->select && level->header != level->select)
            continue;
        const unsigned char *field = level->input.data + level->header;
        ArBytes obj = {field + 60, size};
        char path[AR_PATH] = {0};
        if (level->thin) {
            if (!ar_reference(level, field, path, &select) ||
                !ar_external(plan, path, select, size, context, read_member, &obj)) {
                fprintf(stderr, "invalid thin archive member '%s' at byte %zu\n", path, level->header);
                return 0;
            }
        } else if (!memcmp(field, "#1/", 3)) {
            size_t extra;
            if (!ar_decimal(field + 3, 13, &extra) || !extra || extra >= size)
                return 0;
            obj.data += extra;
            obj.size -= extra;
        }
        if (level->select && obj.size != level->expected)
            return 0;
        level->selected = 1;
        if (ar_magic(obj, 0) || ar_magic(obj, 1)) {
            /* An embedded thin file has no unambiguous filesystem root. */
            if (*depth + 1 == AR_LEVELS || (ar_magic(obj, 1) && (!level->thin || select)))
                return 0;
            for (size_t i = 0; i <= *depth; ++i)
                if (plan->stack[i].input.data == obj.data)
                    return 0;
            ++*depth;
            ++level;
            level->input = obj;
            level->thin = ar_magic(obj, 1);
            level->select = select;
            level->expected = size;
            strcpy(level->path, path);
            if (!ar_fill_index(plan, level))
                return 0;
        } else {
            if (select || obj.size < 20 || plan->count >= AR_MEMBERS)
                return 0;
            for (size_t i = 0; i < plan->count; ++i)
                if (plan->leaves[i].data == obj.data)
                    return 0;
            for (size_t i = 0; i < level->count; ++i)
                if (level->claims[i].header == level->header)
                    level->claims[i].leaf = plan->count;
            plan->leaves[plan->count++] = obj;
        }
    }
}

static inline int ar_write_header(unsigned char *h, const char *name, size_t n) {
    char number[24];
    int len = snprintf(number, sizeof(number), "%zu", n);
    if (len < 1 || len > 10 || strlen(name) > 16)
        return 0;
    memset(h, ' ', 60);
    memcpy(h, name, strlen(name));
    h[16] = h[28] = h[34] = h[40] = '0';
    memcpy(h + 48, number, (size_t)len);
    h[58] = 96;
    h[59] = '\n';
    return 1;
}

static inline void ar_put32(unsigned char *p, size_t value, int little) {
    for (size_t i = 0; i < 4; ++i)
        p[little ? i : 3 - i] = (unsigned char)(value >> (8 * i));
}

/* The host owns the private stage and its final read-only view on every
   return path. A failed append or readback never reaches the linker. */
typedef struct {
    void *context;
    int (*write)(void *, const unsigned char *, size_t);
    unsigned char *(*finish)(void *, size_t);
    unsigned char *view;
    size_t size;
} ArStage;

static inline int ar_append(ArStage *stage, const unsigned char *bytes, size_t n) {
    while (n) {
        size_t chunk = n < 65536 ? n : 65536;
        if (!stage->write(stage->context, bytes, chunk))
            return 0;
        stage->size += chunk;
        bytes += chunk;
        n -= chunk;
    }
    return 1;
}

/* Down-convert only after proving the entire private image fits the
   target's index. Leave the original outside the linker's search path. */
static inline int ar_emit(ArPlan *plan, int darwin, ArCheck check, ArStage *stage) {
    ArLevel *root = plan->stack;
    size_t chars = 0;
    for (size_t i = 0; i < root->count; ++i)
        chars += strlen(root->claims[i].name) + 1;
    size_t metadata = darwin ? 16 + 8 + root->count * 8 + ((chars + 3) & ~(size_t)3)
                             : 4 + root->count * 4 + chars;
    size_t total = 68 + metadata + (metadata & 1);
    for (size_t i = 0; i < plan->count; ++i) {
        size_t size = plan->leaves[i].size;
        plan->offsets[i] = total;
        total += 60 + size + (size & 1);
        if (darwin)
            total += 16 + ((8 - ((plan->offsets[i] + 60) & 7)) & 7);
        if (total > AR_BYTES)
            return 0;
    }
    NativeSymbol *symbols = calloc(root->count, sizeof(*symbols));
    size_t prefix = plan->offsets[0];
    unsigned char *buf = calloc(prefix, 1);
    int ok = 0;
    if (!symbols || !buf)
        goto done;
    memcpy(buf, "!<arch>\n", 8);
    if (!ar_write_header(buf + 8, darwin ? "#1/16" : "/", metadata))
        goto done;
    if (metadata & 1)
        buf[68 + metadata] = '\n';
    if (darwin)
        memcpy(buf + 68, "__.SYMDEF", 9);
    unsigned char *table = buf + 68 + (darwin ? 16 : 0);
    ar_put32(table, root->count * (darwin ? 8 : 1), darwin);
    unsigned char *strings = table + 4 + root->count * (darwin ? 8 : 4);
    if (darwin) {
        ar_put32(strings, chars, 1);
        strings += 4;
    }
    size_t pos = 0;
    for (size_t i = 0; i < root->count; ++i) {
        ArClaim *entry = &root->claims[i];
        if (darwin && (entry->name[0] != '_' || !entry->name[1]))
            goto done;
        if (darwin)
            ar_put32(table + 4 + i * 8, pos, 1);
        ar_put32(table + (i + 1) * (darwin ? 8 : 4), plan->offsets[entry->leaf], darwin);
        size_t n = strlen(entry->name) + 1;
        memcpy(strings + pos, entry->name, n);
        symbols[i].name = (char *)strings + pos + darwin;
        symbols[i].next = i + 1 < root->count ? &symbols[i + 1] : NULL;
        pos += n;
    }
    if (!ar_append(stage, buf, prefix))
        goto done;
    for (size_t i = 0; i < plan->count; ++i) {
        unsigned char h[84] = {0};
        size_t extra = darwin ? 16 + ((8 - ((plan->offsets[i] + 60) & 7)) & 7) : 0;
        char name[24];
        snprintf(name, sizeof(name), darwin ? "meo_m_%08x.o/" : "m%08x.o/", (unsigned)i);
        if (!ar_write_header(h, darwin ? (extra == 16 ? "#1/16" : "#1/20") : name,
                             extra + plan->leaves[i].size))
            goto done;
        if (darwin) {
            if (extra != 16 && extra != 20)
                goto done;
            memcpy(h + 60, name, strlen(name) - 1);
        }
        if (stage->size != plan->offsets[i] || !ar_append(stage, h, 60 + extra) ||
            !ar_append(stage, plan->leaves[i].data, plan->leaves[i].size) ||
            ((plan->leaves[i].size & 1) && !ar_append(stage, (const unsigned char *)"\n", 1)))
            goto done;
    }
    if (stage->size != total || !(stage->view = stage->finish(stage->context, total)) ||
        memcmp(buf, stage->view, prefix))
        goto done;
    for (size_t i = 0; i < plan->count; ++i) {
        size_t offset = plan->offsets[i] + 60;
        if (darwin)
            offset = (offset + 16 + 7) & ~(size_t)7;
        if (memcmp(stage->view + offset, plan->leaves[i].data, plan->leaves[i].size))
            goto done;
    }
    if (!check(stage->view, total, symbols))
        goto done;
    for (size_t i = 0; i < root->count; ++i)
        if (symbols[i].local_definitions != 1) {
            fprintf(stderr, "missing archive definition '%s' at byte %zu\n",
                    root->claims[i].name, root->claims[i].header);
            goto done;
        }
    ok = 1;
done:
    free(buf);
    free(symbols);
    return ok;
}

static inline int ar_normalize(ArBytes input, int darwin, void *context, ArRead read_member,
                               ArCheck check, ArStage *stage) {
    if (!stage || !stage->write || !stage->finish || stage->size || stage->view)
        return 0;
    if (!input.data || !check || input.size > AR_BYTES || (!ar_magic(input, 1) && !ar_magic(input, 0)))
        return 0;
    ArPlan *plan = calloc(1, sizeof(*plan));
    if (!plan)
        return 0;
    size_t depth = 0;
    plan->bytes = input.size;
    plan->stack[0].input = input;
    plan->stack[0].thin = ar_magic(input, 1);
    int ok = ar_walk(plan, context, read_member, &depth) &&
             ar_emit(plan, darwin, check, stage);
    if (!ok) {
        fputs("invalid thin archive or nested index", stderr);
        for (size_t i = 0; i <= depth; ++i)
            fprintf(stderr, " -> %s[%zu]", plan->stack[i].path, plan->stack[i].header);
        for (size_t i = 0; i < plan->files && i < 8; ++i)
            if (plan->captures[i].path)
                fprintf(stderr, " '%s'", plan->captures[i].path);
        fputc('\n', stderr);
    }
    for (size_t i = 0; i <= depth; ++i)
        free(plan->stack[i].claims);
    for (size_t i = 0; i < plan->files; ++i) {
        free(plan->captures[i].owned);
        free(plan->captures[i].path);
    }
    free(plan);
    return ok;
}
#endif
