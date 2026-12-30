struct Host {
    meo_ui_store store;
    const unsigned char *current;
    int fail, detach, close_on_install;
};
static int allocations, disposals, fail_next;
static void *new_bytes(size_t size) {
    if (fail_next) { fail_next = 0; return NULL; }
    void *p = malloc(size);
    if (p) ++allocations;
    return p;
}
static void drop_bytes(void *p) {
    if (!p || allocations <= disposals) abort();
    ++disposals;
    free(p);
}
static int install(void *context, const unsigned char *data, size_t count) {
    struct Host *h = context;
    if (h->fail) return 19;
    h->current = data;
    if (h->close_on_install) meo_ui_close(&h->store);
    return 0;
}
static void detach(void *context) {
    struct Host *h = context;
    if (!h->current || h->current != h->store.data) abort();
    h->current = NULL;
    ++h->detach;
}
static int cancel(void *context, const unsigned char *data, size_t count) {
    struct Host *h = context;
    meo_ui_close(&h->store);
    if (meo_ui_replace(&h->store, data, count) != -1 ||
        meo_ui_access(&h->store, cancel) != -1 || count != 3 ||
        h->current != data || memcmp(data, "a\0b", count)) abort();
    return 23;
}
int storage_test(const char *text) {
    struct Host h = {0};
    meo_ui_store *s = &h.store;
    if (!meo_ui_init(s, &h, install, detach, new_bytes, drop_bytes) ||
        meo_ui_replace(s, (const unsigned char *)text, strlen(text)) ||
        (const void *)h.current == text || memcmp(h.current, "hello", 5)) abort();
    meo_ui_store copy = *s;
    meo_ui_close(&copy);
    if (h.detach || disposals || meo_ui_access(&copy, cancel) != -1) abort();
    const unsigned char *old = h.current;
    fail_next = 1;
    if (meo_ui_replace(s, old, 5) != -2 || h.current != old) abort();
    h.fail = 1;
    if (meo_ui_replace(s, old, 5) != 19 || h.current != old || memcmp(old, "hello", 5)) abort();
    h.fail = 0;
    unsigned char bytes[] = {'a', 0, 'b'};
    if (meo_ui_replace(s, bytes, sizeof bytes)) abort();
    bytes[0] = 'x';
    fail_next = 1;
    if (meo_ui_access(s, cancel) != 23 || h.current || !fail_next || h.detach != 1) abort();
    meo_ui_close(s);
    if (allocations != disposals || h.detach != 1) abort();
    fail_next = 0;
    h.close_on_install = 1;
    if (!meo_ui_init(s, &h, install, detach, new_bytes, drop_bytes) ||
        meo_ui_replace(s, NULL, 0) != -1 || h.current || h.detach != 2) abort();
    meo_ui_close(s);
    return allocations == 4 && disposals == 4;
}
