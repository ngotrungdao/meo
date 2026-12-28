/* Test-only adapter for the OS SQLite runtime. It needs no development
   archive. The installed archive/SDK validation suite is separate. */
#include <stdlib.h>
#include <string.h>
#ifdef DBPROBE_BASELINE
#include <stdio.h>
#endif
#ifdef _WIN32
#include <windows.h>
#define SYMBOL(name) GetProcAddress(lib, "sqlite3_" #name)
#else
#include <dlfcn.h>
#define SYMBOL(name) dlsym(lib, "sqlite3_" #name)
#endif

#if defined(__APPLE__) && defined(DBPROBE_BASELINE)
#include <sqlite3.h>
#else
typedef struct sqlite3 sqlite3;
typedef struct sqlite3_stmt sqlite3_stmt;
#endif
typedef void (*Destroy)(void *);
#define COPY_NOW ((Destroy)-1)
#define LOAD(name, result, params) \
    result (*api_##name) params = (result (*) params)SYMBOL(name); \
    if (!api_##name) { rc = __LINE__; goto unload; }
#define REQUIRE(test) do { if (!(test)) { rc = __LINE__; goto cleanup; } } while (0)

struct counts {
    int opens, closes, prepared, finalized;
    int allocated, freed, copies, bytes, binds, bound_bytes;
};

static int publish_copy(struct counts *c, unsigned char *out, const void *data, size_t n, int fail) {
    unsigned char *copy = fail ? NULL : malloc(n);
    if (!copy) return 0;
    c->allocated++;
    memcpy(copy, data, n);
    c->copies++;
    c->bytes += (int)n;
    memcpy(out, copy, n);
    c->copies++;
    c->bytes += (int)n;
    free(copy);
    c->freed++;
    return 1;
}

#ifdef PHASE23_QUERY
#include <stdint.h>
static int cancel_query(void *seen) {
    ++*(int *)seen;
    return 1;
}
int sqlite_rows(void *out, int64_t capacity) {
    if (!out || capacity < 2) return -1;
    unsigned char rows[2];
#else
int sqlite_lifetime(void) {
#endif
#ifdef _WIN32
    HMODULE lib = LoadLibraryExW(L"winsqlite3.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
#elif defined(__APPLE__)
    void *lib = dlopen("/usr/lib/libsqlite3.dylib", RTLD_LOCAL | RTLD_NOW);
#else
    void *lib = dlopen("libsqlite3.so.0", RTLD_LOCAL | RTLD_NOW);
#endif
    if (!lib) return -1;
    int rc = 0, value = 0;
#ifdef PHASE23_QUERY
    LOAD(progress_handler, void, (sqlite3 *, int, int (*)(void *), void *))
    LOAD(column_int, int, (sqlite3_stmt *, int))
#endif
    LOAD(open, int, (const char *, sqlite3 **))
    LOAD(close, int, (sqlite3 *))
    LOAD(close_v2, int, (sqlite3 *))
    LOAD(prepare_v2, int, (sqlite3 *, const char *, int, sqlite3_stmt **, const char **))
    LOAD(bind_text, int, (sqlite3_stmt *, int, const char *, int, Destroy))
    LOAD(bind_blob, int, (sqlite3_stmt *, int, const void *, int, Destroy))
    LOAD(step, int, (sqlite3_stmt *))
    LOAD(column_type, int, (sqlite3_stmt *, int))
    LOAD(column_blob, const void *, (sqlite3_stmt *, int))
    LOAD(column_text, const unsigned char *, (sqlite3_stmt *, int))
    LOAD(column_bytes, int, (sqlite3_stmt *, int))
    LOAD(errcode, int, (sqlite3 *))
    LOAD(reset, int, (sqlite3_stmt *))
    LOAD(finalize, int, (sqlite3_stmt *))
    LOAD(shutdown, int, (void))
    LOAD(memory_used, long long, (void))
#ifdef DBPROBE_BASELINE
    LOAD(libversion, const char *, (void))
    LOAD(memory_highwater, long long, (int))
    LOAD(column_int, int, (sqlite3_stmt *, int))
    const char *mode = getenv("MEO_SQLITE_CASE");
    long long peak = 0;
#ifdef __APPLE__
    /* The OS default can disable counters. Only opt in for a dedicated
       measurement process, before SQLite initializes or owns any handles. */
    LOAD(config, int, (int, ...))
    if (mode && api_config(SQLITE_CONFIG_MEMSTATUS, 1) != SQLITE_OK) {
        rc = __LINE__;
        goto unload;
    }
#endif
#endif
    struct counts c = {0};
    sqlite3 *db = NULL;
    sqlite3_stmt *query = NULL, *bad = NULL;
    char input[] = {'a', 0, 'b'};
    REQUIRE(api_open(":memory:", &db) == 0 && db);
    c.opens++;
#ifdef PHASE23_QUERY
    /* Cancel inside the VM. Remove the callback before the stack cookie expires.
       Finalize acknowledges interruption and returns the connection to service. */
    int seen = 0;
    REQUIRE(api_prepare_v2(db, "SELECT 1 UNION ALL SELECT 2", -1, &query, NULL) == 0 && query);
    ++c.prepared;
    api_progress_handler(db, 1, cancel_query, &seen);
    int interrupted = api_step(query);
    api_progress_handler(db, 0, NULL, NULL);
    int acknowledged = api_finalize(query);
    query = NULL;
    ++c.finalized;
    REQUIRE(seen && interrupted == 9 && acknowledged == 9);
    REQUIRE(api_prepare_v2(db, "SELECT 7 UNION ALL SELECT 42", -1, &query, NULL) == 0 && query);
    ++c.prepared;
    for (int i = 0; i < 2; ++i) {
        REQUIRE(api_step(query) == 100);
        rows[i] = (unsigned char)api_column_int(query, 0);
    }
    REQUIRE(api_step(query) == 101);
    int complete = api_finalize(query);
    query = NULL;
    ++c.finalized;
    REQUIRE(complete == 0);
#endif
#ifdef DBPROBE_BASELINE
    /* A separate process keeps the scalar high-water mark independent. */
    if (mode && !strcmp(mode, "scalar")) {
        REQUIRE(api_prepare_v2(db, "SELECT 6*7", -1, &query, NULL) == 0 && query);
        c.prepared++;
        REQUIRE(api_step(query) == 100);
        value = api_column_int(query, 0);
        REQUIRE(value == 42 && api_step(query) == 101);
        int result = api_finalize(query);
        query = NULL;
        c.finalized++;
        REQUIRE(result == 0);
        REQUIRE(api_prepare_v2(db, "SELECT FROM", -1, &query, NULL) == 1 && !query);
        REQUIRE(api_close_v2(db) == 0);
        db = NULL;
        c.closes++;
        goto cleanup;
    }
#endif
    REQUIRE(api_prepare_v2(db, "SELECT ?1, ?2, NULL, '', X''", -1, &query, NULL) == 0 && query);
    c.prepared++;
    REQUIRE(api_prepare_v2(db, "SELECT abs(-9223372036854775808)", -1, &bad, NULL) == 0 && bad);
    c.prepared++;
    REQUIRE(api_bind_text(query, 1, input, sizeof input, COPY_NOW) == 0);
    c.binds++;
    c.bound_bytes += sizeof input;
    REQUIRE(api_bind_blob(query, 2, input, sizeof input, COPY_NOW) == 0);
    c.binds++;
    c.bound_bytes += sizeof input;
    memset(input, 'x', sizeof input);
    REQUIRE(api_step(query) == 100);
    REQUIRE(api_column_type(query, 2) == 5);
    unsigned char saved[6] = {0};
    for (int i = 0; i < 5; ++i) {
        if (i == 2) continue;
        int blob = i == 1 || i == 4;
        REQUIRE(api_column_type(query, i) == (blob ? 4 : 3));
        const void *bytes = blob ? api_column_blob(query, i) : api_column_text(query, i);
        if (!bytes) REQUIRE(api_errcode(db) != 7); /* distinguish empty from OOM */
        int n = api_column_bytes(query, i);
        REQUIRE(n == (i < 2 ? 3 : 0));
        if (!n) continue;
        REQUIRE(bytes != NULL);
        REQUIRE(!publish_copy(&c, saved + 3*i, bytes, (size_t)n, 1));
        REQUIRE(!memcmp(saved + 3*i, "\0\0\0", 3));
        REQUIRE(publish_copy(&c, saved + 3*i, bytes, (size_t)n, 0));
        /* Conversion may invalidate the old pointer. Never use it again. */
        REQUIRE(blob ? api_column_text(query, i) != NULL : api_column_blob(query, i) != NULL);
    }
    REQUIRE(api_step(query) == 101);
    REQUIRE(api_reset(query) == 0);
    int busy = api_close(db);
    if (!busy) db = NULL;
    REQUIRE(busy == 5);
    int step_error = api_step(bad);
    REQUIRE(step_error == 1);
    int finalize_error = api_finalize(bad);
    bad = NULL;
    c.finalized++;
    REQUIRE(finalize_error == step_error);
    int done = api_finalize(query);
    query = NULL;
    c.finalized++;
    REQUIRE(done == 0 && !memcmp(saved, "a\0ba\0b", 6));
    int retry = api_close(db);
    if (!retry) db = NULL;
    REQUIRE(retry == 0);
    c.closes++;
cleanup:
    if (bad) api_finalize(bad);
    if (query) api_finalize(query);
    if (db && api_close_v2(db) && !rc) rc = __LINE__;
    if (!rc && (c.opens != c.closes || c.prepared != c.finalized || c.allocated != c.freed))
        rc = __LINE__;
#ifdef DBPROBE_BASELINE
    peak = api_memory_highwater(0);
#endif
    int shutdown_status = api_shutdown();
    long long live = api_memory_used();
    if ((shutdown_status || live) && !rc) rc = __LINE__;
#ifdef DBPROBE_BASELINE
    if (!rc && mode) {
        fprintf(stderr, "MEO SQLite %s %lld %lld %d %d %d %d %d %d %d %d %d %d %d\n",
                api_libversion(), peak, live, shutdown_status, c.opens, c.closes, c.prepared,
                c.finalized, c.allocated, c.freed, c.copies, c.bytes, c.binds, c.bound_bytes);
    }
#endif
unload:
#ifdef _WIN32
    if (!FreeLibrary(lib) && !rc) rc = __LINE__;
#else
    if (dlclose(lib) && !rc) rc = __LINE__;
#endif
#ifdef PHASE23_QUERY
    if (!rc) memcpy(out, rows, sizeof rows);
#endif
    return rc ? rc : value;
}
