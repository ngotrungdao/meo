/* Independent SQLite caller. No access to the Meo runtime. */
#include "provider.h"
#include "sqlite3.h"
#include <stdlib.h>

typedef struct {
    Reply reply;
    uint64_t ticket;
    int retired;
} Policy;
static int opens, closes, installs, drops, prepared, finalized, calls, stops, active;

static void retire(void *ptr) {
    Policy *p = ptr;
    if (p->retired++) abort();
    ++drops;
}

static void transform(sqlite3_context *ctx, int argc, sqlite3_value **argv) {
    Policy *p = sqlite3_user_data(ctx);
    if (!p || p->retired || !active || argc != 1) abort();
    int64_t answer;
    ++calls;
    if (p->reply(p->ticket, sqlite3_value_int64(argv[0]), &answer)) {
        ++stops;
        sqlite3_result_error_code(ctx, SQLITE_ABORT);
        return;
    }
    sqlite3_result_int64(ctx, answer);
}

int64_t trace(void) { return opens * 100 + calls * 10 + stops; }

int64_t settled(void) {
    return !active && opens == closes && installs == drops && prepared == finalized;
}

int64_t query(int64_t seed, Reply reply, uint64_t ticket) {
    static const char sql[] =
        "WITH RECURSIVE chain(n,x) AS (VALUES(0,?1) UNION ALL "
        "SELECT n+1,transform(x) FROM chain WHERE n<3) SELECT sum(x) FROM chain";
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    Policy policy = {reply, ticket, 0};
    if (!settled()) abort();
    ++active;
    int before = stops;
    int rc = sqlite3_open(":memory:", &db);
    if (db) ++opens;
    if (!rc) {
        ++installs;
        rc = sqlite3_create_function_v2(db, "transform", 1, SQLITE_UTF8,
                                        &policy, transform, NULL, NULL, retire);
    }
    if (!rc) rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (stmt) ++prepared;
    if (!rc) rc = sqlite3_bind_int64(stmt, 1, seed);
    if (!rc) rc = sqlite3_step(stmt);
    int64_t value = rc == SQLITE_ROW ? sqlite3_column_int64(stmt, 0) : -rc;
    if (stops != before && (rc != SQLITE_ABORT || stops != before + 1)) abort();
    if (stmt) { sqlite3_finalize(stmt); ++finalized; }
    if (db) {
        if (sqlite3_next_stmt(db, NULL) || sqlite3_close(db)) abort();
        ++closes;
    }
    --active;
    if (!settled()) abort();
    return value;
}
