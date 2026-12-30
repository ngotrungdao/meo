/* Give the vendor functions private test names in this translation
   unit only. The generated imports and adapters call real C functions
   with the original signatures. Internal SQLite calls bypass the ledger. */
#define sqlite3_open vendor_open
#define sqlite3_prepare_v2 vendor_prepare
#define sqlite3_step vendor_step
#define sqlite3_finalize vendor_finalize
#define sqlite3_close_v2 vendor_close
#include "sqlite3.c"
#undef sqlite3_open
#undef sqlite3_prepare_v2
#undef sqlite3_step
#undef sqlite3_finalize
#undef sqlite3_close_v2
#include <stdio.h>
#include <stdlib.h>

static int opens, closes, prepared, finalized, steps;
int sqlite3_open(const char *name, sqlite3 **db) {
    int status = vendor_open(name, db);
    if (*db) ++opens;
    return status;
}
int sqlite3_prepare_v2(sqlite3 *db, const char *sql, int n, sqlite3_stmt **stmt, const char **tail) {
    int status = vendor_prepare(db, sql, n, stmt, tail);
    if (*stmt) ++prepared;
    return status;
}
int sqlite3_step(sqlite3_stmt *stmt) {
    ++steps;
    return vendor_step(stmt);
}
int sqlite3_finalize(sqlite3_stmt *stmt) {
    if (!stmt || ++finalized > prepared) abort();
    return vendor_finalize(stmt);
}
int sqlite3_close_v2(sqlite3 *db) {
    if (!db || sqlite3_next_stmt(db, 0) || ++closes > opens) abort();
    return vendor_close(db);
}

int reply_main(int, char **);
static void balanced(void) {
    if (opens != closes || prepared != finalized || sqlite3_shutdown() != SQLITE_OK ||
        sqlite3_memory_used() != 0) abort();
    fprintf(stderr, "databases=%d statements=%d steps=%d sqlite_live=0\n", opens, prepared, steps);
}
int main(int argc, char **argv) {
    if (atexit(balanced)) return 2;
    return reply_main(argc, argv);
}
