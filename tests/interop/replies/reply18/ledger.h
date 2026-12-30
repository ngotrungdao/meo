/* Only used by the single-worker allocation probe. Tags follow the
   allocation ledger's dense slots, including non-LIFO failure cleanup. */
enum Kind { Other, Object, Weak, Keys, IDs, Descriptors, Output, Text, Storage, Kinds };
typedef struct {
    size_t opened, closed, allocated, released;
} Resource;
static Resource resources[Kinds];
static enum Kind tags[2048];
static __thread enum Kind origin;
static size_t people_freed;
static int is_person(void *p);

static void identify(const char *fn, const char *expr) {
    origin = Other;
    if (!strcmp(fn, "meo_allocate_object")) origin = Object;
    else if (!strcmp(fn, "meo_weak_acquire")) origin = Weak;
    else if (!strcmp(fn, "meo_map_put_entry")) origin = Keys;
    else if (!strcmp(fn, "meo_reply_register"))
        origin = strstr(expr, "uint64_t") ? IDs : Descriptors;
    else if (!strcmp(fn, "meo_reply_stage")) origin = Output;
    else if (!strncmp(fn, "meo_string_", 11)) origin = Text;
    else if (!strcmp(fn, "meo_list_copy_buffer")) origin = Storage;
}
static void acquire(size_t slot, size_t size) {
    if (slot >= sizeof(tags)/sizeof(tags[0])) abort();
    tags[slot] = origin;
    ++resources[origin].opened;
    resources[origin].allocated += size;
}
static void retire(size_t slot, size_t last, void *ptr, size_t size) {
    enum Kind kind = tags[slot];
    if (kind == Object && is_person(ptr)) ++people_freed;
    ++resources[kind].closed;
    resources[kind].released += size;
    tags[slot] = tags[last];
}
#define MEO_PROBE_ALLOCATOR_ORIGIN identify
#define MEO_PROBE_TRACK acquire
#define MEO_PROBE_UNTRACK retire
