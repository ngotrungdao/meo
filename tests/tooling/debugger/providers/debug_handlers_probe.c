/* Deterministic failures that a live LLDB session cannot reliably induce. */
#include "../../../../driver/debug/debug_view.h"
#include "../../../../driver/debug/ownership_snapshot.h"
#include "../../../../compiler/src/debug/source_stamp.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#undef malloc
#undef calloc
#undef realloc
#undef strdup
#undef free

static size_t live;
void debug_task_graph_probe(void);
int fail_handle_index, fail_handle_storage;
static int fail_tasks, fail_handler, fail_preview, fail_registry, fail_cache;
void *debug_malloc(size_t n) {
    void *p = malloc(n);
    if (p) ++live;
    return p;
}
void *debug_calloc(size_t n, size_t size, const char *caller) {
    if (fail_handle_index && !strcmp(caller, "grow_handles")) {
        fail_handle_index = 0;
        return NULL;
    }
    if (fail_tasks == 2 && !strcmp(caller, "start_task_page")) {
        fail_tasks = 0;
        return NULL;
    }
    if (fail_tasks && !strcmp(caller, "start_snapshot")) {
        fail_tasks = 0;
        return NULL;
    }
    if (fail_cache && !strcmp(caller, "start_details") && size == sizeof(OwnerCache)) {
        fail_cache = 0;
        return NULL;
    }
    if (fail_registry && (!strcmp(caller, "registry_record") || !strcmp(caller, "valid_snapshot"))) {
        fail_registry = 0;
        return NULL;
    }
    if (fail_preview && !strcmp(caller, "start_prefetch")) {
        fail_preview = 0;
        return NULL;
    }
    if (fail_handler && !strcmp(caller, "collect_throw_handler_lines") && !--fail_handler)
        return NULL;
    void *p = calloc(n, size);
    if (p) ++live;
    return p;
}
void *debug_realloc(void *p, size_t n) {
    if (fail_handle_storage) {
        fail_handle_storage = 0;
        return NULL;
    }
    if (!p) return debug_malloc(n);
    assert(n);
    return realloc(p, n);
}
char *debug_strdup(const char *s) {
    char *p = debug_malloc(strlen(s) + 1);
    if (p) strcpy(p, s);
    return p;
}
void debug_free(void *p) {
    if (p) {
        assert(live);
        --live;
        free(p);
    }
}

#define free debug_free
static unsigned long long seq;
static int installs, restores, resumes;
static char error[256];

static int record(void *unused, const char *data, size_t length) {
    (void)unused;
    assert(strlen(data) == length);
    if (strstr(data, "\"variables\"") || strstr(data, "\"readMemory\"")) {
        assert(sscanf(data, "{\"seq\":%llu", &seq) == 1);
        return 1;
    }
    if (strstr(data, "\"continue\"")) {
        ++resumes;
    } else {
        assert(sscanf(data, "{\"seq\":%llu", &seq) == 1);
        if (strstr(data, "\"breakpoints\":[]")) ++restores;
        else {
            assert(strstr(data, "\"line\":2"));
            ++installs;
        }
    }
    return 1;
}

static char *translate(MeoDebugView *v, const char *message, int expected) {
    char *out = NULL;
    size_t size;
    int result = meo_debug_view_translate(v, message, strlen(message), &out, &size,
                                          error, sizeof(error));
    if (result != expected) fprintf(stderr, "translation expected %d, got %d for %.160s\n", expected, result, message);
    assert(result == expected);
    return out;
}

static char *reply(MeoDebugView *v, int verified, int expected) {
    char response[256];
    snprintf(response, sizeof(response),
        "{\"type\":\"response\",\"command\":\"setBreakpoints\",\"request_seq\":%llu,"
        "\"success\":true,\"body\":{\"breakpoints\":[{\"id\":21,\"verified\":%s}]}}",
        seq, verified ? "true" : "false");
    return translate(v, response, expected);
}

static void exercise(int mode) {
    installs = restores = resumes = 0;
    MeoDebugView *v = meo_debug_view_create("test.json", error, sizeof(error));
    assert(v);
    meo_debug_view_set_writer(v, record, NULL);
    free(translate(v, "{\"type\":\"response\",\"command\":\"stackTrace\",\"success\":true,"
        "\"body\":{\"stackFrames\":[{\"name\":\"test_fn\",\"id\":1,\"line\":1,"
        "\"source\":{\"path\":\"test.meo\"}}]}}", 1));
    const char *step = "{\"type\":\"request\",\"seq\":7,\"command\":\"next\",\"arguments\":{\"threadId\":1}}";
    size_t size;
    char *out = NULL;
    meo_debug_view_observe_request(v, step, strlen(step));
    fail_handler = mode >= 5 ? mode - 4 : 0;
    int result = meo_debug_view_redirect_step_request(v, step, strlen(step), &out, &size,
                                                     error, sizeof(error));
    if (mode >= 5) {
        assert(result == -1 && !installs && !resumes && !fail_handler);
        meo_debug_view_destroy(v);
        return;
    }
    assert(result == 2);
    assert(installs == 1 && !resumes);
    free(reply(v, mode != 0, 2));
    assert(resumes == (mode != 0));
    if (mode == 1) {
        free(translate(v, "{\"type\":\"event\",\"event\":\"stopped\",\"body\":{\"reason\":\"pause\"}}", 2));
    } else if (mode == 2) {
        const char *end = "{\"type\":\"request\",\"command\":\"disconnect\",\"seq\":8}";
        assert(!meo_debug_view_redirect_step_request(v, end, strlen(end), &out, &size,
                                                    error, sizeof(error)));
    } else if (mode == 3) {
        free(translate(v, "{\"type\":\"response\",\"request_seq\":7,\"command\":\"continue\","
                          "\"success\":false}", 2));
    } else if (mode == 4) {
        free(translate(v, "{\"type\":\"event\",\"event\":\"stopped\",\"body\":{\"reason\":\"breakpoint\","
                          "\"hitBreakpointIds\":[22]}}", 2));
    }
    assert(restores == 1);
    if (mode != 2) {
        out = reply(v, 1, 1);
        assert(out && strstr(out, mode == 1 ? "\"pause\"" : mode == 4 ? "\"breakpoint\"" : "\"next\""));
        free(out);
    }
    meo_debug_view_destroy(v);
}

static void paused_read(int mode) {
    MeoDebugView *v = meo_debug_view_create("test.json", error, sizeof(error));
    assert(v);
    meo_debug_view_set_writer(v, record, NULL);
    free(translate(v, "{\"type\":\"response\",\"command\":\"stackTrace\",\"success\":true,"
        "\"body\":{\"stackFrames\":[{\"name\":\"test_fn\",\"id\":77,\"line\":1,"
        "\"source\":{\"path\":\"test.meo\"}}]}}", 1));
    const char *request = "{\"type\":\"request\",\"seq\":9,\"command\":\"evaluate\","
                          "\"arguments\":{\"frameId\":1,\"expression\":\"textValue2\"}}";
    char *out = NULL;
    size_t size;
    assert(meo_debug_view_rewrite_evaluate_request(v, request, strlen(request), &out, &size,
                                                   error, sizeof(error)) == 1);
    assert(strstr(out, "meo_v_test"));
    free(out);
    fail_preview = mode == 4;
    free(translate(v, "{\"type\":\"response\",\"command\":\"evaluate\",\"request_seq\":9,"
        "\"success\":true,\"body\":{\"type\":\"MeoString\",\"variablesReference\":7,\"result\":\"{}\"}}", mode == 4 ? -1 : 2));
    if (mode == 4) {
        assert(!fail_preview);
        meo_debug_view_destroy(v);
        return;
    }
    char response[512];
    snprintf(response, sizeof(response), "{\"type\":\"response\",\"command\":\"variables\","
        "\"request_seq\":%llu,\"success\":true,\"body\":{\"variables\":["
        "{\"name\":\"length\",\"value\":\"1\"},{\"name\":\"bytes\",\"value\":\"0x1000\"}]}}", seq);
    free(translate(v, response, 2));
    if (mode != 2) {
        if (mode == 1)
            free(translate(v, "{\"type\":\"event\",\"event\":\"invalidated\"}", 0));
        snprintf(response, sizeof(response), "{\"type\":\"response\",\"command\":\"readMemory\","
            "\"request_seq\":%llu,\"success\":true,\"body\":{\"data\":\"%s\"}}", seq,
            mode == 3 ? "" : "YQ==");
        out = translate(v, response, 1);
        assert(strstr(out, mode == 1 ? "interrupted" : mode == 3 ? "unavailable" : "[1 bytes]"));
        free(out);
    }
    meo_debug_view_destroy(v);
}

/* Synthetic LLDB wire replies exercise the whole paused reader, including
   suspending and resuming an evaluation without exposing raw memory. */
static unsigned long long address, requested;
static unsigned reads;
static int owner_writer(void *unused, const char *message, size_t length) {
    (void)unused;
    assert(length == strlen(message));
    assert(sscanf(message, "{\"seq\":%llu", &seq) == 1);
    const char *memory = strstr(message, "\"memoryReference\":");
    if (memory) {
        assert(sscanf(memory, "\"memoryReference\":\"0x%llx\",\"count\":%llu",
                      &address, &requested) == 2);
        ++reads;
    } else assert(strstr(message, "meo_debug_snapshot") || strstr(message, "meo_debug_tasks"));
    return 1;
}

static char *owner_reply(MeoDebugView *v, const void *bytes, size_t n, int expected) {
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *src = bytes;
    char message[4096];
    size_t at = snprintf(message, sizeof(message),
        "{\"type\":\"response\",\"request_seq\":%llu,\"command\":\"readMemory\","
        "\"success\":true,\"body\":{\"address\":\"0x%llx\",\"data\":\"", seq, address);
    assert(at+4*((n+2)/3)+4 < sizeof(message));
    for (size_t i = 0; i < n; i += 3) {
        unsigned bits = (unsigned)src[i] << 16;
        if (i+1 < n) bits |= (unsigned)src[i+1] << 8;
        if (i+2 < n) bits |= src[i+2];
        message[at++] = alphabet[bits >> 18];
        message[at++] = alphabet[(bits >> 12) & 63];
        message[at++] = i+1 < n ? alphabet[(bits >> 6) & 63] : '=';
        message[at++] = i+2 < n ? alphabet[bits & 63] : '=';
    }
    strcpy(message+at, "\"}}");
    return translate(v, message, expected);
}

enum OwnerCase {
    NORMAL, CANCEL, INVALIDATE, DISCONNECT, SHORT, WRONG_ADDRESS, NO_CACHE,
    NO_TABLE, NO_SCRATCH, UNREADABLE, CORRUPT,
    PAGE_OK, PAGE_CANCEL, PAGE_RESUME, PAGE_DISCONNECT, PAGE_CYCLE, PAGE_SHORT, PAGE_NO_MEMORY
};

static void task_read(enum OwnerCase mode) {
    MeoDebugView *v = meo_debug_view_create("test.json", error, sizeof(error));
    assert(v);
    meo_debug_view_set_writer(v, owner_writer, NULL);
    free(translate(v, "{\"type\":\"response\",\"command\":\"stackTrace\",\"success\":true,"
        "\"body\":{\"stackFrames\":[{\"name\":\"test_fn\",\"id\":77,\"line\":1,"
        "\"source\":{\"path\":\"test.meo\"}}]}}", 2));
    char unavailable[192];
    snprintf(unavailable, sizeof(unavailable),
             "{\"type\":\"response\",\"command\":\"evaluate\",\"request_seq\":%llu,"
             "\"success\":false}", seq);
    free(translate(v, unavailable, 1));
    const char *request = "{\"type\":\"request\",\"seq\":9,\"command\":\"scopes\","
                          "\"arguments\":{\"frameId\":1}}";
    char *out = NULL;
    size_t size;
    assert(meo_debug_view_rewrite_evaluate_request(v, request, strlen(request), &out, &size,
                                                   error, sizeof(error)) == 1);
    assert(strstr(out, "\"frameId\":77"));
    free(out);
    fail_tasks = mode == NO_TABLE;
    free(translate(v, "{\"type\":\"response\",\"command\":\"scopes\",\"request_seq\":9,"
                   "\"success\":true,\"body\":{\"scopes\":[]}}", fail_tasks ? -1 : 2));
    assert(!fail_tasks);
    if (mode == NO_TABLE) { meo_debug_view_destroy(v); return; }
    char response[256];
    snprintf(response, sizeof(response),
        "{\"type\":\"response\",\"command\":\"evaluate\",\"request_seq\":%llu,"
        "\"success\":true,\"body\":{\"result\":\"0x8000\"}}", seq);
    free(translate(v, response, 2));
    uint64_t words[21] = {0x4d544b03, 1, 1, 0x9000, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 1, 0xa000, 1, 0xb000, 0};
    assert(requested == sizeof(words) && address == 0x8000);
    if (mode == DISCONNECT) { meo_debug_view_destroy(v); return; }
    if (mode == CANCEL) {
        const char *cancel = "{\"type\":\"request\",\"command\":\"cancel\",\"arguments\":{\"requestId\":9}}";
        meo_debug_view_observe_request(v, cancel, strlen(cancel));
    }
    if (mode == INVALIDATE)
        free(translate(v, "{\"type\":\"event\",\"event\":\"continued\"}", 0));
    if (mode == WRONG_ADDRESS) ++address;
    if (mode == CORRUPT) words[13] = UINT64_MAX;
    out = owner_reply(v, words, sizeof(words) - (mode == SHORT), 1);
    assert(out && (strstr(out, "Meo tasks") != NULL) == (mode == NORMAL || mode >= PAGE_OK));
    if (mode == CANCEL || mode == INVALIDATE) assert(strstr(out, "\"success\":false"));
    free(out);
    if (mode >= PAGE_OK) {
        request = "{\"type\":\"request\",\"seq\":10,\"command\":\"variables\","
                  "\"arguments\":{\"variablesReference\":2}}";
        assert(meo_debug_view_rewrite_evaluate_request(v, request, strlen(request), &out, &size,
                                                       error, sizeof(error)) == 1);
        assert(strstr(out, "threads"));
        free(out);
        fail_tasks = mode == PAGE_NO_MEMORY ? 2 : 0;
        out = translate(v, "{\"type\":\"response\",\"command\":\"threads\",\"request_seq\":10,"
                        "\"success\":true,\"body\":{\"threads\":[]}}", mode == PAGE_NO_MEMORY ? 1 : 2);
        assert(!fail_tasks);
        if (mode == PAGE_NO_MEMORY) {
            assert(out && strstr(out, "\"success\":false"));
            free(out);
        } else if (mode != PAGE_DISCONNECT) {
            if (mode == PAGE_CANCEL || mode == PAGE_RESUME) {
                const char *interrupt = mode == PAGE_CANCEL ?
                    "{\"type\":\"request\",\"command\":\"cancel\",\"arguments\":{\"requestId\":10}}" :
                    "{\"type\":\"request\",\"command\":\"continue\"}";
                meo_debug_view_observe_request(v, interrupt, strlen(interrupt));
            }
            uint64_t block[64] = {1, 1, 0, 5, 0, 0, 0, 0};
            assert(address == 0x9000 && requested == sizeof(block));
            if (mode == PAGE_CYCLE) block[7] = 0x9000;
            out = owner_reply(v, block, sizeof(block)-(mode == PAGE_SHORT), 1);
            assert(out && strstr(out, "\"command\":\"variables\""));
            assert((strstr(out, "\"success\":true") != NULL) == (mode == PAGE_OK));
            free(out);
        }
    }
    meo_debug_view_destroy(v);
}

static void lazy_read(enum OwnerCase mode) {
    MeoDebugView *v = meo_debug_view_create("test.json", error, sizeof(error));
    assert(v);
    meo_debug_view_set_writer(v, owner_writer, NULL);
    reads = 0;
    free(translate(v, "{\"type\":\"response\",\"command\":\"stackTrace\",\"success\":true,"
        "\"body\":{\"stackFrames\":[{\"name\":\"test_fn\",\"id\":77,\"line\":1,"
        "\"source\":{\"path\":\"test.meo\"}}]}}", 2));
    char response[256];
    snprintf(response, sizeof(response),
        "{\"type\":\"response\",\"command\":\"evaluate\",\"request_seq\":%llu,"
        "\"success\":true,\"body\":{\"result\":\"0x8000\"}}", seq);
    free(translate(v, response, 2));
    uint64_t header[MEO_SNAPSHOT_WORDS] = {MEO_REGISTRY, 33, 0, 0, 0x1000, 0, 10, 7, 9, 7, 6, 6, 40, 40, 8};
    assert(requested == sizeof(header) && address == 0x8000);
    free(owner_reply(v, header, sizeof(header), 1));
    assert(reads == 1);
    const char *request = "{\"type\":\"request\",\"seq\":9,\"command\":\"evaluate\","
                          "\"arguments\":{\"frameId\":1,\"expression\":\"nodeOwner\"}}";
    char *out = NULL;
    size_t size;
    assert(meo_debug_view_rewrite_evaluate_request(v, request, strlen(request), &out, &size,
                                                   error, sizeof(error)) == 1);
    assert(strstr(out, "meo_v_node"));
    free(out);
    fail_cache = mode == NO_CACHE;
    fail_registry = mode == NO_TABLE;
    out = translate(v, "{\"type\":\"response\",\"command\":\"evaluate\",\"request_seq\":9,"
        "\"success\":true,\"body\":{\"type\":\"MeoObject *\",\"result\":\"0x1050\"}}",
        mode == NO_TABLE ? 1 : 2);
    assert(!fail_cache && !fail_registry);
    if (mode == DISCONNECT) {
        meo_debug_view_destroy(v);
        return;
    }
    if (mode == CANCEL) {
        const char *cancel = "{\"type\":\"request\",\"command\":\"cancel\",\"arguments\":{\"requestId\":9}}";
        meo_debug_view_observe_request(v, cancel, strlen(cancel));
    }
    if (mode == INVALIDATE)
        free(translate(v, "{\"type\":\"event\",\"event\":\"invalidated\"}", 0));
    if (mode == UNREADABLE) {
        snprintf(response, sizeof(response), "{\"type\":\"response\",\"command\":\"readMemory\","
            "\"request_seq\":%llu,\"success\":false}", seq);
        free(translate(v, response, 2));
        assert(address == 0x1000 && requested == 96);
    }
    uint64_t memory[33*16 + OWNER_WINDOW/8] = {0};
    for (size_t i = 0; i < 33; ++i) {
        uint64_t *row = memory+16*i;
        row[6] = i ? 0x1000+128*(i-1) : 0;
        row[7] = i == 32 ? 0 : 0x1000+128*(i+1);
        row[9] = i+1;
    }
    if (mode == CORRUPT) memory[16*32+9] = 1; /* duplicate in the final window */
    fail_registry = mode == NO_SCRATCH;
    while (!out) {
        assert(reads <= 35 && address >= 0x1000 && address <= 0x2000 && requested <= OWNER_WINDOW);
        uint64_t *src = memory+(address-0x1000)/8;
        int last = address == 0x2000 || mode == SHORT || mode == WRONG_ADDRESS ||
                   mode == CANCEL || mode == INVALIDATE;
        if (mode == WRONG_ADDRESS) address += 8;
        out = owner_reply(v, src, requested-(mode == SHORT), last ? 1 : 2);
    }
    assert(!fail_registry);
    if (mode == NORMAL) assert(reads == 1+4096/OWNER_WINDOW+1);
    if (mode == NO_CACHE) assert(reads == 34);
    if (mode == CANCEL || mode == INVALIDATE)
        assert(reads == 2 && strstr(out, mode == CANCEL ? "cancelled" : "interrupted"));
    else if (mode == NORMAL || mode == NO_CACHE || mode == UNREADABLE)
        assert(strstr(out, "Node #1 (strong, root)"));
    else assert(strstr(out, "<unavailable>") && !strstr(out, "0x1050"));
    free(out);
    meo_debug_view_destroy(v);
}

static void registry_reads(void) {
    OwnerCache cache = {0};
    RegistryRead lookup = {.address=0x1000, .bytes=96};
    unsigned char page[OWNER_WINDOW] = {0};
    cache_window(&cache, lookup.address, page);
    assert(cached_record(&cache, &lookup));
    lookup.address += OWNER_WINDOW-8;
    assert(!cached_record(&cache, &lookup) && !registry_window(&lookup));
    lookup.address = 0x1000;
    for (size_t i = 1; i <= OWNER_SLOTS; ++i)
        cache_window(&cache, lookup.address+i*OWNER_WINDOW, page);
    assert(!cached_record(&cache, &lookup));
    uint64_t header[15] = {MEO_REGISTRY, 33, 0, 0, 0x1000, 0, 10, 7, 9, 7, 6, 6, 40, 40, 8};
    RegistryRead p = {0};
    fail_registry = 1;
    assert(!registry_record(&p, header) && !p.rows && !live);
    header[1] = UINT64_MAX;
    assert(!registry_record(&p, header) && !p.rows);
    header[1] = 33;
    assert(registry_record(&p, header) == 1);
    for (size_t i = 0; i < 33; ++i) {
        uint64_t row[12] = {0};
        row[6] = p.previous;
        row[7] = i == 32 ? 0 : p.address+128;
        row[9] = 33-i;
        assert(registry_record(&p, row) == (i == 32 ? 2 : 1));
    }
    fail_registry = 1;
    assert(!valid_snapshot(p.rows) && !fail_registry);
    assert(valid_snapshot(p.rows) && object_row(p.rows, 0x1000+80)[3] == 33);
    free(p.rows);
    p = (RegistryRead){0};
    assert(registry_record(&p, header) == 1);
    uint64_t broken[12] = {0};
    broken[6] = 42;
    assert(!registry_record(&p, broken));
    free(p.rows);
    assert(!live);
}

static void ownership_records(void) {
    uint64_t words[MEO_SNAPSHOT_WORDS] = {
        0x4d454f01, 2, 1, 0,
        10, 0, 0, 1,
        20, 10, 30, 2
    };
    words[132] = 30;
    words[133] = 20;
    assert(valid_snapshot(words));
    words[5] = 20;
    assert(!valid_snapshot(words)); /* parent cycle */
    words[5] = 0;
    words[133] = 99;
    assert(!valid_snapshot(words)); /* target outside this isolate */
    words[133] = 0;
    assert(!valid_snapshot(words)); /* one-sided expiry */
    words[10] = 0;
    assert(valid_snapshot(words));
    words[1] = 33;
    assert(!valid_snapshot(words));
    words[0] = MEO_REGISTRY;
    assert(!valid_snapshot(words) && !object_row(words, 10));
    puts("PASS ownership cycle, isolate, expiry and capacity guards");
}

int main(void) {
    debug_task_graph_probe();
    assert(!live && !fail_handle_index && !fail_handle_storage);
    puts("PASS task graph bounds, handle growth, rollback and allocation failures, zero live allocations");
    registry_reads();
    ownership_records();
    const char source[] = "throw;\ncatch;\n";
    FILE *file = fopen("test.meo", "wb");
    assert(file && fputs(source, file) >= 0 && !fclose(file));
    MeoDebugMap *map = meo_debug_map_create();
    assert(map && meo_debug_map_set_compiler(map, "meo", "test", 49));
    assert(meo_debug_map_set_source_root(map, ".", "relative-to-source-root"));
    assert(meo_debug_map_add_source(map, "test.meo", "utf-8") == 0);
    assert(meo_map_stamp_source(map, 0, meo_source_stamp(source, strlen(source))));
    MeoDebugFunction fn = {"test", "probe.test", "test_fn", 0, 0, 13, 0, NULL, 0, 0, NULL};
    MeoDebugHandler handler = {0, 0, MEO_DEBUG_HANDLER_CATCH, 0, 6, 7, 13};
    MeoDebugThrowSite site = {0, 0, MEO_DEBUG_THROW_SITE_THROW, 0, 6, "Bad", NULL, 0, NULL};
    assert(meo_debug_map_add_function(map, &fn) == 0);
    MeoDebugLocal local = {0};
    local.name = "textValue2";
    local.c_name = "meo_v_test";
    local.type = "string";
    assert(meo_debug_map_add_local(map, &local) == 0);
    MeoDebugField field = {"idValue", "meo_v_id", "int64", MEO_DEBUG_OWNERSHIP_VALUE};
    local.fields = &field;
    local.field_count = 1;
    local.name = "nodeOwner";
    local.c_name = "meo_v_node";
    local.type = "Node";
    local.ownership = MEO_DEBUG_OWNERSHIP_STRONG;
    assert(meo_debug_map_add_local(map, &local) == 1);
    assert(meo_debug_map_add_handler(map, &handler) == 0);
    assert(meo_debug_map_add_throw_site(map, &site) == 0);
    file = fopen("test.json", "wb");
    assert(file && meo_debug_map_write(map, file) && !fclose(file));
    meo_debug_map_destroy(map);
    assert(!live);
    for (int i = 0; i < 7; ++i) {
        exercise(i);
        assert(!live);
    }
    for (int i = 0; i < 5; ++i) {
        paused_read(i);
        assert(!live);
    }
#ifdef _WIN32
    assert(!_putenv_s("MEO_DEBUG_TASKS", "1"));
#else
    assert(!setenv("MEO_DEBUG_TASKS", "1", 1));
#endif
    const enum OwnerCase task_modes[] = {
        NORMAL, CANCEL, INVALIDATE, DISCONNECT, SHORT, WRONG_ADDRESS, NO_TABLE, CORRUPT,
        PAGE_OK, PAGE_CANCEL, PAGE_RESUME, PAGE_DISCONNECT, PAGE_CYCLE, PAGE_SHORT, PAGE_NO_MEMORY
    };
    for (size_t i = 0; i < sizeof(task_modes)/sizeof(*task_modes); ++i) {
        task_read(task_modes[i]);
        assert(!live);
    }
    puts("PASS task reads, cancellation, corruption and allocation failure, zero live allocations");
#ifdef _WIN32
    assert(!_putenv_s("MEO_DEBUG_OWNERSHIP", "1"));
#else
    assert(!setenv("MEO_DEBUG_OWNERSHIP", "1", 1));
#endif
    for (int i = NORMAL; i <= CORRUPT; ++i) {
        lazy_read(i);
        assert(!live);
    }
    puts("PASS lazy ownership cache, cancellation, corrupt reads and allocation failures, zero live allocations");
    puts("PASS paused reads, invalidation, disconnect and short reads, zero live allocations");
    puts("PASS handler restoration, interruption and allocation failures, zero live allocations");
    return 0;
}
