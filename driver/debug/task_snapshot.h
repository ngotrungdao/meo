/* Private to debug_view.c. All reads are relative to a pause-local handle.
   No debugger pointer is accepted from the client or returned to it. */
#ifndef MEO_TASK_SNAPSHOT_H
#define MEO_TASK_SNAPSHOT_H

#include "../../compiler/src/debug/task_layout.h"

static int render_debug_scalar(char *text, size_t capacity, const char *type,
                               unsigned kind, const void *bytes, size_t size) {
    if (!size || size > sizeof(uint64_t) || capacity < 32) return 0;
    uint64_t bits = 0;
    memcpy(&bits, bytes, (size_t)size);
    if (kind == MEO_TASK_BOOL) {
        if (bits > 1) return 0;
        strcpy(text, bits ? "true" : "false");
    } else if (kind == MEO_TASK_FLOAT) {
        if (size == 4) {
            float f;
            memcpy(&f, bytes, sizeof(f));
            snprintf(text, capacity, "%.9g", f);
        } else if (size == 8) {
            double d;
            memcpy(&d, bytes, sizeof(d));
            snprintf(text, capacity, "%.17g", d);
        } else return 0;
    } else {
        char number[32];
        if (kind == MEO_TASK_SIGNED || kind == MEO_TASK_ENUM) {
            if (size < 8 && (bits & (UINT64_C(1) << (8*size-1))))
                bits |= UINT64_MAX << (8*size);
            snprintf(number, sizeof(number), "%lld", (long long)bits);
        } else snprintf(number, sizeof(number), "%llu", (unsigned long long)bits);
        if (kind == MEO_TASK_ENUM || kind == MEO_TASK_UNSIGNED_ENUM) snprintf(text, capacity, "%s(%s)", type, number);
        else strcpy(text, number);
    }
    return 1;
}

enum { TASK_WORDS = 21, TASK_PAGE = 16, TASK_READS = 128, TASK_WINDOW = 512,
       TASK_ROWS = 1, TASK_FRAMES, TASK_LOCALS, TASK_FIELDS, TASK_LIST,
       TASK_MAP, TASK_PAIR, TASK_STRING, TASK_RESOURCE, TASK_CAPTURES };

typedef struct {
    uint64_t address;
    size_t length;
    unsigned char *bytes;
} TaskBlock;

typedef struct TaskPage {
    DebugHandle handle;
    const uint64_t *graph;
    TaskBlock cache[TASK_READS];
    size_t count, bytes, need;
    uint64_t address;
    int complete;
    char *source;
    size_t source_length;
    uint32_t source_id;
} TaskPage;

static void free_task_page(TaskPage *page) {
    if (!page) return;
    for (size_t i = 0; i < page->count; ++i) free(page->cache[i].bytes);
    free(page->source);
    free(page);
}

static void task_cache_add(TaskPage *page, uint64_t address, size_t length, unsigned char *copy) {
    page->cache[page->count++] = (TaskBlock){address, length, copy};
    page->bytes += length;
}

/* Replay a single bounded page after a cache miss. Never keep a partial
   response, dangling JSON node or table pointer across an LLDB round trip. */
static const void *task_bytes(TaskPage *p, uint64_t address, size_t n) {
    if (p->need || !address || !n || n > 4096 || address > UINT64_MAX-n) return NULL;
    for (size_t i = p->count; i; --i) {
        TaskBlock *b = &p->cache[i-1];
        if (address >= b->address && n <= b->length && address-b->address <= b->length-n)
            return b->bytes + (address-b->address);
    }
    p->address = address;
    p->need = n;
    return NULL;
}

static const uint64_t *task_words(TaskPage *p, uint64_t address, unsigned n) {
    if (address % 8) return NULL;
    const void *data = task_bytes(p, address, n*8);
    return (uintptr_t)data % 8 ? NULL : data;
}

static const uint64_t *task_snapshot(MeoDebugView *v, unsigned frame) {
    for (size_t i = 0; i < 8; ++i)
        if (v->tasks[i].frame == frame) return v->tasks[i].words;
    return NULL;
}

static int valid_tasks(MeoDebugView *v, const uint64_t *w) {
    (void)v;
    return w[0] == 0x4d544b03 &&
        w[17] && !(w[17]%8) && w[18] <= (UINT64_MAX-w[17])/(8*MEO_TASK_TYPE_WORDS) &&
        w[19] && !(w[19]%8) && w[20] <= (UINT64_MAX-w[19])/(8*MEO_TASK_EDGE_WORDS) && w[1] && w[2] && w[3] && !(w[3]%8) &&
        w[8] == w[2] && w[9] == w[1] && w[11] == 1 && w[13] <= 7 &&
        (!(w[13]&1) || !w[14]) && w[16] && (!w[4] ||
        (w[4] != w[2] && (w[5] == w[1] || w[5] == w[4]) && (w[7] == 7 || w[7] == 8)));
}

static int task_item(MeoDebugView *v, MeoJson *items, DebugHandle h, unsigned node,
                     const char *name, const char *value, const char *type, const char *role) {
    h.frame = 0;
    h.task_node = node;
    unsigned ref = node ? publish_handle(v, h) : 0;
    if (node && !ref) return 0;
    MeoJson *item = meo_json_new_object();
    if (!item || !set_owned_member(item, "name", meo_json_new_string(name)) ||
        !set_owned_member(item, "variablesReference", meo_json_new_number_unsigned(ref)) ||
        (type && !set_owned_member(item, "type", meo_json_new_string(type))) ||
        (role && !set_owned_member(item, "meoOwnership", meo_json_new_string(role))) ||
        !(value ? set_owned_member(item, "value", meo_json_new_string(value))
                : set_owned_member(item, "expensive", meo_json_new_bool(0))) ||
        !meo_json_append(items, item)) {
        meo_json_free(item);
        return 0;
    }
    return 1;
}

static int task_scope(MeoDebugView *v, MeoJson *scopes, DebugHandle h) {
    return task_item(v, scopes, h, TASK_ROWS, "Meo tasks", NULL, NULL, NULL);
}

static int task_more(MeoDebugView *v, MeoJson *items, DebugHandle h, const char *kind) {
    return task_item(v, items, h, h.task_node, "[more]", kind, NULL, NULL);
}

static int task_row(MeoDebugView *v, MeoJson *items, DebugHandle h, const uint64_t *r) {
    static const char *const states[] = {"", "running", "awaiting", "waiting on channel",
        "waiting on I/O", "ready", "other isolate (frames unavailable)",
        "completed", "cancelled", "suspended"};
    char name[64], value[256], target[48] = "", parent[48] = "";
    snprintf(name, sizeof(name), "Task #%llu", (unsigned long long)r[0]);
    if (r[2]) snprintf(parent, sizeof(parent), ", parent #%llu", (unsigned long long)r[2]);
    if (r[4]) snprintf(target, sizeof(target), " #%llu", (unsigned long long)r[4]);
    snprintf(value, sizeof(value), "%s%s, isolate #%llu%s%s%s%s", states[r[3]], target,
             (unsigned long long)r[1], parent, r[5]&1 ? ", cancellation pending" : "",
             r[5]&2 ? ", atomic" : "", r[5]&4 ? ", finally" : "");
    h.task_cursor = r[6];
    h.task_index = h.task_limit = 0;
    h.task_layout = r[3];
    h.raw = r[0];
    return task_item(v, items, h, TASK_FRAMES, name, value, NULL, NULL);
}

static int task_rows(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h, const uint64_t *w) {
    unsigned shown = 0;
    if (!h.task_cursor) {
        if (!task_row(v, items, h, w+8)) return 0;
        ++shown;
        h.task_cursor = w[3];
        h.task_limit = w[16];
    }
    while (h.task_cursor && shown < TASK_PAGE) {
        const uint64_t *r = task_words(p, h.task_cursor, 8);
        if (!r || !h.task_limit || !r[0] || (h.task_index && r[0] >= h.task_index) ||
            (r[3] == 6 ? r[1] != r[0] || r[1] == w[1] || r[6] : r[1] != w[1]) ||
            r[3] < 2 || r[3] > 9 || r[3] == 7 || r[3] == 8 || r[5] > 7 ||
            (r[3] == 2) != (r[4] != 0) || ((r[5]&1) && r[6])) return 0;
        --h.task_limit;
        h.task_index = r[0];
        h.task_cursor = r[7];
        if (r[0] == w[2]) continue;
        if (!task_row(v, items, h, r)) return 0;
        ++shown;
    }
    if (h.task_cursor) return h.task_limit && task_more(v, items, h, "tasks");
    if (h.task_limit) return 0;
    if (w[4]) {
        uint64_t terminal[8] = {w[4], w[5], w[6], w[7]};
        return task_row(v, items, h, terminal);
    }
    return 1;
}

static int task_frames(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h) {
    unsigned shown = 0, visited = 0;
    while (h.task_cursor && shown < TASK_PAGE && visited++ < 64) {
        const uint64_t *r = task_words(p, h.task_cursor, 4);
        if (!r || !r[3] || (h.task_limit && r[3] != h.task_limit) ||
            (!!r[1] != (r[3] != 1)) || r[0] > meo_debug_map_statement_count(v->map)) return 0;
        h.task_cursor = r[1];
        h.task_limit = r[3]-1;
        if (!r[0]) continue;
        const MeoDebugStatement *s = &meo_debug_map_statements(v->map)[r[0]-1];
        if (!p->source || p->source_id != s->source_id) {
            free(p->source);
            p->source_id = s->source_id;
            p->source = checked_source(v, s->source_id, &p->source_length);
        }
        const char *text = p->source;
        size_t length = p->source_length;
        char name[256], location[1024];
        snprintf(name, sizeof(name), "[%llu] %s", (unsigned long long)h.task_index++,
                 meo_debug_map_functions(v->map)[s->function_id].qualified_name);
        DebugHandle child = h;
        child.task_cursor = r[2];
        child.task_index = 0;
        child.task_limit = meo_debug_map_local_count(v->map) + 1;
        child.task_layout = r[0];
        unsigned node = 0;
        if (text && s->begin <= length) {
            if (r[2]) node = TASK_LOCALS;
            snprintf(location, sizeof(location), "%s:%llu (%s)",
                     meo_debug_map_sources(v->map)[s->source_id].path,
                     line_at_offset(text, length, s->begin),
                     h.task_layout == 1 ? "running" : node ? "parked" : "locals unavailable");
        } else snprintf(location, sizeof(location), "source unavailable");
        if (!task_item(v, items, child, node, name, location, NULL, NULL)) return 0;
        ++shown;
    }
    if (h.task_cursor) return task_more(v, items, h, "frames");
    if (shown) return 1;
    return task_item(v, items, h, 0, "[frames]", h.task_layout == 7 ? "completed" :
                     h.task_layout == 8 ? "cancelled" : "unavailable", NULL, NULL);
}

/* Every page resolves its node from the paused executable's immutable graph.
   A client can only refer to a published handle, never an address or type ID. */
static int task_range(uint64_t address, uint64_t count, uint64_t stride) {
    return address && stride && count <= (UINT64_MAX-address)/stride;
}

static const uint64_t *task_type(TaskPage *p, uint64_t id) {
    const uint64_t *g = p->graph;
    if (!id || id > g[1]) return NULL;
    const uint64_t *n = task_words(p, g[0]+(id-1)*8*MEO_TASK_TYPE_WORDS, MEO_TASK_TYPE_WORDS);
    if (!n || n[0] > MEO_TASK_CALLABLE || n[3] > g[3] || n[4] > g[3]-n[3]) return NULL;
    return n;
}

static const uint64_t *task_edge(TaskPage *p, const uint64_t *n, uint64_t index) {
    if (index >= n[4]) return NULL;
    const uint64_t *e = task_words(p, p->graph[2]+(n[3]+index)*8*MEO_TASK_EDGE_WORDS,
                                   MEO_TASK_EDGE_WORDS);
    if (!e || !e[0] || e[0] > p->graph[1] || e[1] > MEO_DEBUG_OWNERSHIP_UNKNOWN) return NULL;
    return e;
}

static int task_label(TaskPage *p, const uint64_t *label, char *text, size_t capacity) {
    if (!label[1] || label[1] >= capacity) return 0;
    const unsigned char *data = task_bytes(p, label[0], (size_t)label[1]);
    if (!data || memchr(data, 0, label[1]) || !debug_value_utf8(data, label[1])) return 0;
    memcpy(text, data, label[1]);
    text[label[1]] = 0;
    return 1;
}

static int task_string(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h,
                       const char *name, const char *type) {
    if (h.task_index > h.task_limit ||
        (h.task_limit && !task_range(h.task_cursor, h.task_limit, 1))) return 0;
    uint64_t left = h.task_limit-h.task_index;
    size_t n = left < 4096 ? (size_t)left : 4096;
    const unsigned char *data = n ? task_bytes(p, h.task_cursor+h.task_index, n) :
                                    (const unsigned char *)"";
    if (!data) return 0;
    size_t consumed = string_boundary(data, n, left);
    if (n && !consumed) return 0;
    char *preview = render_string_bytes(data, consumed, left);
    if (!preview) return 0;
    h.task_index += consumed;
    int ok = task_item(v, items, h, h.task_index < h.task_limit ? TASK_STRING : 0,
                       name, preview, type, "value");
    free(preview);
    return ok;
}

/* Resolve a class through the declared base chain only. Reject unrelated
   types and cycles, even if an address is present in the ownership table. */
static int task_matches(TaskPage *p, uint64_t address, const uint64_t *n) {
    const uint64_t *type = task_words(p, address, 1);
    if (!type || !n[5]) return 0;
    uint64_t tag = *type;
    for (unsigned i = 0; tag != n[5]; ++i) {
        if (n[0] != MEO_TASK_OBJECT || i >= TASK_READS) return 0;
        const uint64_t *info = task_words(p, tag, 3);
        if (!info || !info[2] || info[2] == tag) return 0;
        tag = info[2];
    }
    return 1;
}

static int task_value(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h,
                      const char *name, const char *type, MeoDebugOwnership role,
                      uint64_t address, const uint64_t *layout) {
    static const char *const roles[] = {"value", "strong", "weak", "embedded", "borrowed", "native", "unknown"};
    char text[256] = "<unavailable>";
    unsigned node = 0;
    uint64_t kind = layout[0], size = layout[1], nullable = layout[2];
    h.task_index = 0;
    if (!address || !kind) goto show;
    if (kind >= MEO_TASK_OBJECT && kind <= MEO_TASK_RESOURCE) {
        if (kind == MEO_TASK_RESOURCE ? role != MEO_DEBUG_OWNERSHIP_NATIVE :
            role < MEO_DEBUG_OWNERSHIP_STRONG || role > MEO_DEBUG_OWNERSHIP_EMBEDDED) return 0;
        const uint64_t *slot = task_words(p, address, 1);
        if (!slot) return 0;
        if (!*slot) { strcpy(text, "null"); goto show; }
        const uint64_t *owners = ownership(v, h.owner_frame);
        int expired = 0;
        const uint64_t *object = role == MEO_DEBUG_OWNERSHIP_WEAK ?
            weak_row(owners, *slot, &expired) : object_row(owners, *slot);
        if (!object || (role != MEO_DEBUG_OWNERSHIP_WEAK && object[1] != h.task_limit)) {
            if (expired) strcpy(text, "<expired>");
            goto show;
        }
        if (!task_matches(p, object[0], layout)) return 0;
        char raw[32];
        snprintf(raw, sizeof(raw), "0x%llx", (unsigned long long)*slot);
        owner_summary(v, h, role, type, raw, text, sizeof(text));
        h.task_cursor = h.task_limit = object[0];
        if (kind == MEO_TASK_LIST) node = TASK_LIST;
        else if (kind == MEO_TASK_MAP || kind == MEO_TASK_SET) node = TASK_MAP;
        else if (kind == MEO_TASK_RESOURCE) {
            if (layout[2] > UINT64_MAX-object[0]) return 0;
            /* Only test whether Meo still has a handle. Its value is never
               a read address, a child or a value in a protocol response. */
            const uint64_t *handle = task_words(p, object[0]+layout[2], 1);
            if (!handle) return 0;
            snprintf(text, sizeof(text), "NativeResource #%llu (%s, %s)",
                     (unsigned long long)object[3], *handle ? "open" : "closed",
                     object[1] ? "embedded" : "strong");
            node = TASK_RESOURCE;
        } else if (layout[4]) node = TASK_FIELDS;
    } else {
        if ((role != MEO_DEBUG_OWNERSHIP_VALUE && kind != MEO_TASK_CALLABLE) ||
            !task_range(address, size, 1) || !size) return 0;
        if (nullable) {
            const unsigned char *present = task_bytes(p, address, 1);
            if (!present || *present > 1 || nullable >= size) return 0;
            if (!*present) { strcpy(text, "null"); goto show; }
            address += nullable;
            size -= nullable;
        }
        if (kind == MEO_TASK_CALLABLE) {
            if (size < 16 || layout[6] > MEO_DEBUG_OWNERSHIP_WEAK) return 0;
            if (role != MEO_DEBUG_OWNERSHIP_EMBEDDED) role = (MeoDebugOwnership)layout[6];
            const uint64_t *target = task_words(p, address, 1);
            if (!target) return 0;
            if (!*target) { strcpy(text, "<unbound callable>"); goto show; }
            int expired = 0;
            const uint64_t *obj = weak_row(ownership(v, h.owner_frame), *target, &expired);
            if (!obj || (role == MEO_DEBUG_OWNERSHIP_STRONG && obj[1]) ||
                (role == MEO_DEBUG_OWNERSHIP_EMBEDDED &&
                         (obj[0] != h.offset || obj[1] != h.task_limit))) {
                if (expired) strcpy(text, "<expired>");
                goto show;
            }
            snprintf(text, sizeof(text), "callable (live target #%llu)", (unsigned long long)obj[3]);
            h.task_cursor = h.task_limit = obj[0];
            node = layout[4] ? TASK_CAPTURES : 0;
        } else if (kind == MEO_TASK_STRUCT) {
            snprintf(text, sizeof(text), "%s", type);
            h.task_cursor = address;
            if (layout[4]) node = TASK_FIELDS;
        } else if (kind == MEO_TASK_STRING) {
            if (size != 24) return 0;
            const uint64_t *str = task_words(p, address, 3);
            if (!str || (str[2] && str[1] > str[2])) return 0;
            h.task_cursor = str[0];
            h.task_limit = str[1];
            return task_string(v, p, items, h, name, type);
        } else {
            if (size != 1 && size != 2 && size != 4 && size != 8) return 0;
            const void *bytes = task_bytes(p, address, (size_t)size);
            if (!bytes) return 0;
            if (!render_debug_scalar(text, sizeof(text), type, kind, bytes, (size_t)size)) return 0;
        }
    }
show:
    return task_item(v, items, h, node, name, text, type,
                     (unsigned)role < sizeof(roles)/sizeof(*roles) ? roles[role] : "unknown");
}

static int task_locals(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h) {
    const MeoDebugStatement *site = &meo_debug_map_statements(v->map)[h.task_layout-1];
    unsigned visited = 0;
    while (h.task_cursor && visited++ < TASK_PAGE) {
        const uint64_t *slot = task_words(p, h.task_cursor, 4);
        if (!slot || !slot[0] || slot[0] >= h.task_limit || !slot[3]) return 0;
        h.task_limit = slot[0];
        h.task_cursor = slot[2];
        const MeoDebugLocal *l = &meo_debug_map_locals(v->map)[slot[0]-1];
        if (l->function_id != site->function_id) return 0;
        if (l->has_scope && (site->begin < l->scope_begin || site->begin >= l->scope_end)) continue;
        const uint64_t *layout = task_type(p, slot[3]);
        if (!layout) return 0;
        DebugHandle child = h;
        child.local = l;
        child.task_layout = slot[3];
        child.task_limit = 0;
        if (!task_value(v, p, items, child, l->name, l->type, l->ownership, slot[1], layout)) return 0;
    }
    return !h.task_cursor || task_more(v, items, h, "locals");
}

/* Only use a member after checking its representation against the extent
   of the containing field, list stride or concrete map entry. */
static int task_member(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h,
                       const uint64_t *edge, const char *display, uint64_t base,
                       uint64_t extent, uint64_t entry) {
    if (!edge || !task_range(base, extent, 1)) return 0;
    const uint64_t *type = task_type(p, edge[0]);
    if (!type) return 0;
    uint64_t width = type[0] >= MEO_TASK_OBJECT && type[0] <= MEO_TASK_RESOURCE ? 8 : type[1];
    if (edge[2] >= extent || width > extent-edge[2]) return 0;
    uint64_t address = base+edge[2];
    char name[4097], label[4097];
    if ((!display && !task_label(p, edge+3, name, sizeof(name))) ||
        !task_label(p, edge+5, label, sizeof(label))) return 0;
    MeoDebugOwnership role = (MeoDebugOwnership)edge[1];
    if (role == MEO_DEBUG_OWNERSHIP_WEAK && (entry || h.task_node == TASK_LIST)) {
        /* Collection weak slots contain entries. A weak key also stores
           its control separately. Validate both back-links before display. */
        if (extent < 8 || edge[7] > extent-8) return 0;
        uint64_t slot = edge[7] ? base+edge[7] : address;
        const uint64_t *ptr = task_words(p, slot, 1);
        if (!ptr || !*ptr) return 0;
        const uint64_t *weak = task_words(p, *ptr, entry ? 6 : 3);
        if (!weak || !weak[0]) return 0;
        if (entry) {
            if (weak[1] || weak[3] != slot || weak[4] != h.task_cursor || weak[5] != entry) return 0;
            if (edge[7]) {
                const uint64_t *control = task_words(p, address, 1);
                if (!control || *control != weak[0]) return 0;
            }
        } else if (weak[1] != h.task_cursor || weak[2] != h.task_index) return 0;
        address = *ptr;
    } else if (type[0] == MEO_TASK_CALLABLE && edge[7]) {
        if (extent < 8 || edge[7] > extent-8) return 0;
        const uint64_t *owner = task_words(p, base+edge[7], 1);
        if (!owner) return 0;
        h.offset = *owner;
        role = MEO_DEBUG_OWNERSHIP_EMBEDDED;
    }
    h.task_layout = edge[0];
    return task_value(v, p, items, h, display ? display : name, label, role, address, type);
}

static int task_fields(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h) {
    const uint64_t *n = task_type(p, h.task_layout);
    if (!n || (n[0] != MEO_TASK_OBJECT && n[0] != MEO_TASK_STRUCT) || n[2] >= n[1]) return 0;
    unsigned shown = 0;
    while (h.task_index < n[4] && shown++ < TASK_PAGE) {
        const uint64_t *edge = task_edge(p, n, h.task_index);
        if (n[0] == MEO_TASK_STRUCT && n[6] && h.task_index == 1) {
            if (n[1]-n[2] < 4 || n[4] != 2) return 0;
            const unsigned char *status = task_bytes(p, h.task_cursor, 4);
            if (!status) return 0;
            uint32_t code;
            memcpy(&code, status, sizeof(code));
            if (!meo_debug_received(code)) return 1;
        }
        if (!task_member(v, p, items, h, edge, NULL, h.task_cursor, n[1]-n[2], 0)) return 0;
        ++h.task_index;
    }
    return h.task_index == n[4] || task_more(v, items, h, "fields");
}

static int task_captures(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h) {
    const uint64_t *n = task_type(p, h.task_layout);
    const uint64_t *target = task_words(p, h.task_cursor, 1);
    if (!n || n[0] != MEO_TASK_CALLABLE || !target) return 0;
    /* Generated environment classes carry a unique tag. A bound method
       with the same signature has no accessible closure environment. */
    unsigned checked = 0;
    while (h.task_index < n[4] && checked++ < 128) {
        const uint64_t *e = task_edge(p, n, h.task_index++);
        if (!e) return 0;
        if (e[2] != *target) continue;
        const uint64_t *env = task_type(p, e[0]);
        if (!env || env[0] != MEO_TASK_OBJECT || env[5] != *target) return 0;
        if (!env[4]) return task_item(v, items, h, 0, "[captures]", "none", NULL, NULL);
        h.task_layout = e[0];
        h.task_index = 0;
        h.task_node = TASK_FIELDS;
        return task_fields(v, p, items, h);
    }
    if (h.task_index < n[4]) return task_more(v, items, h, "closure metadata");
    return task_item(v, items, h, 0, "[captures]", "unavailable", NULL, NULL);
}

static int task_list(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h) {
    const uint64_t *n = task_type(p, h.task_layout);
    if (!n || n[0] != MEO_TASK_LIST || n[4] != 1 || n[2] > UINT64_MAX-h.task_cursor) return 0;
    const uint64_t *edge = task_edge(p, n, 0);
    const uint64_t *list = task_words(p, h.task_cursor+n[2], 6);
    if (!edge || !list || list[4] > list[5] || !n[1] ||
        (edge[1] == MEO_DEBUG_OWNERSHIP_EMBEDDED ? list[2] != 0 : list[2] != n[1])) return 0;
    uint64_t data = list[2] ? list[1] : list[0];
    if (list[4] && !task_range(data, list[4], n[1])) return 0;
    unsigned shown = 0;
    while (h.task_index < list[4] && shown++ < TASK_PAGE) {
        char name[48];
        snprintf(name, sizeof(name), "[%llu]", (unsigned long long)h.task_index);
        if (!task_member(v, p, items, h, edge, name, data+h.task_index*n[1], n[1], 0)) return 0;
        ++h.task_index;
    }
    return h.task_index == list[4] || task_more(v, items, h, "elements");
}

static int task_map(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h) {
    const uint64_t *n = task_type(p, h.task_layout);
    int pair = h.task_node == TASK_PAIR;
    if (!n || (n[0] != MEO_TASK_MAP && n[0] != MEO_TASK_SET) || n[1] < 32 ||
        n[2] > UINT64_MAX-h.task_cursor || n[4] != (n[0] == MEO_TASK_MAP ? 2 : 1)) return 0;
    const uint64_t *map = task_words(p, h.task_cursor+n[2], 8);
    if (!map || !map[0] || map[0] != n[6] || map[2] > map[3] || map[3] > map[4] ||
        (uint32_t)map[7] || (map[4] && !task_range(map[1], map[4], 16))) return 0;
    const uint64_t *width = task_words(p, map[0], 1);
    if (!width || *width != n[1]) return 0;
    /* Use the order array after the hash slots. No hashing or equality. */
    uint64_t ordered = map[1]+map[4]*8;
    unsigned shown = 0;
    while (h.task_index < map[2] && shown++ < TASK_PAGE) {
        const uint64_t *ptr = task_words(p, ordered+h.task_index*8, 1);
        if (!ptr || !task_range(*ptr, n[1], 1)) return 0;
        const uint64_t *entry = task_words(p, *ptr, 4);
        if (!entry || entry[1] != h.task_index) return 0;
        char name[48];
        snprintf(name, sizeof(name), "[%llu]", (unsigned long long)h.task_index);
        if (pair || n[0] == MEO_TASK_SET) {
            for (unsigned i = 0; i < n[4]; ++i) {
                const uint64_t *e = task_edge(p, n, i);
                if (!e) return 0;
                if (!i && e[1] == MEO_DEBUG_OWNERSHIP_EMBEDDED) {
                    if (e[2] > n[1]-8) return 0;
                    const uint64_t *key = task_words(p, *ptr+e[2], 1);
                    if (!key || *key != entry[3]) return 0;
                }
                if (!task_member(v, p, items, h, e, pair ? NULL : name, *ptr, n[1], *ptr)) return 0;
            }
            if (pair) return 1;
        } else if (!task_item(v, items, h, TASK_PAIR, name, "key, value", NULL, NULL)) return 0;
        ++h.task_index;
    }
    return !pair && (h.task_index == map[2] || task_more(v, items, h, "entries"));
}

static int task_resource(MeoDebugView *v, TaskPage *p, MeoJson *items, DebugHandle h) {
    const uint64_t *n = task_type(p, h.task_layout);
    const uint64_t *owners = ownership(v, h.owner_frame);
    const uint64_t *self = object_row(owners, h.task_cursor);
    if (!n || n[0] != MEO_TASK_RESOURCE || !self || n[6] > UINT64_MAX-h.task_cursor) return 0;
    const uint64_t *info = task_words(p, h.task_cursor+n[6], 3);
    if (!info) return 0;
    char epoch[32], count[32], provider[48] = "none", parent[48] = "root";
    snprintf(epoch, sizeof(epoch), "%llu", (unsigned long long)info[0]);
    snprintf(count, sizeof(count), "%llu", (unsigned long long)info[2]);
    if (self[1]) {
        const uint64_t *owner = object_row(owners, self[1]);
        if (!owner) return 0;
        snprintf(parent, sizeof(parent), "#%llu", (unsigned long long)owner[3]);
    }
    if (info[1]) {
        const uint64_t *other = object_row(owners, info[1]);
        if (!other || other == self || !self[1] || other[1] != self[1] ||
            !task_matches(p, info[1], n)) return 0;
        snprintf(provider, sizeof(provider), "#%llu", (unsigned long long)other[3]);
    }
    return task_item(v, items, h, 0, "parent", parent, NULL, NULL) &&
           task_item(v, items, h, 0, "provider", provider, NULL, NULL) &&
           task_item(v, items, h, 0, "dependents", count, NULL, NULL) &&
           task_item(v, items, h, 0, "view epoch", epoch, NULL, NULL);
}

static int task_variables(MeoDebugView *v, MeoJson *root, TaskPage *p) {
    DebugHandle h = p->handle;
    const uint64_t *w = task_snapshot(v, h.owner_frame);
    if (!w) return 0;
    p->graph = w+17;
    MeoJson *body = meo_json_new_object();
    if (!set_owned_member(root, "body", body)) return 0;
    MeoJson *items = meo_json_new_array();
    if (!set_owned_member(body, "variables", items)) return 0;
    switch (h.task_node) {
    case TASK_ROWS: return task_rows(v, p, items, h, w);
    case TASK_FRAMES: return task_frames(v, p, items, h);
    case TASK_LOCALS: return task_locals(v, p, items, h);
    case TASK_FIELDS: return task_fields(v, p, items, h);
    case TASK_LIST: return task_list(v, p, items, h);
    case TASK_MAP: case TASK_PAIR: return task_map(v, p, items, h);
    case TASK_RESOURCE: return task_resource(v, p, items, h);
    case TASK_CAPTURES: return task_captures(v, p, items, h);
    case TASK_STRING: {
        char name[56];
        snprintf(name, sizeof(name), "[byte %llu]", (unsigned long long)h.task_index);
        return task_string(v, p, items, h, name, "string");
    }
    default: return 0;
    }
}

#endif
