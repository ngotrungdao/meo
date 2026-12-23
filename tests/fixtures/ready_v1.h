/* Single-isolate, one outstanding Signal. No borrowed pointer survives a call. */
static uint8_t local_live, local_armed;
static int64_t local_number;
static void localDrain(void) {
    if (local_live || local_armed) abort();
}
static uint8_t *localAcquire(void) {
    static int installed;
    if (!installed) {
        if (atexit(localDrain)) abort();
        installed = 1;
    }
    localDrain();
    local_live = 1;
    local_number = 9;
    return &local_live;
}
static void localDrop(uint8_t *state) {
    if (state != &local_live || !local_live || local_armed) abort();
    local_live = 0;
}
static int64_t localPrepare(void *state, int64_t number, _Bool ok, struct vo4_utf8_view text) {
    if (state != &local_live || !local_live || local_armed) abort();
    if (text.length != 3 || memcmp(text.bytes, "abc", 3)) abort();
    local_number = number;
    return ok ? 0 : 5;
}
static int64_t localArm(uint8_t *state, uint64_t id) {
    if (state != &local_live || !local_live || local_armed == !!id) abort();
    local_armed = !!id;
    if (id && local_number == 42) vo4_ready_notify(id);
    return 0;
}
static int64_t localValue(void *state) {
    if (state != &local_live || !local_live || local_armed) abort();
    return local_number;
}
