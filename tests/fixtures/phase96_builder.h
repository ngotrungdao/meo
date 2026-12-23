/* Experiment only. The profiler installs this file in a disposable std.text.
   No borrowed bytes outlive the call. Only the original object can mutate or
   close its storage. Input spans may overlap that storage during append. */
typedef struct TrialBuilder {
    struct TrialBuilder *owner;
    char *data;
    size_t length, capacity, generation;
} TrialBuilder;
typedef struct { TrialBuilder *owner; size_t generation; } TrialBorrow;

static void trial_start(TrialBuilder *b) {
    *b = (TrialBuilder){.owner = b};
}

static int trial_grow(TrialBuilder *b, size_t capacity, const char *suffix, size_t n) {
    if (b->owner != b || b->generation == SIZE_MAX || capacity == SIZE_MAX ||
        n > SIZE_MAX - b->length || capacity < b->length + n) return 0;
    char *next = malloc(capacity);
    if (!next) return 0;
    if (b->length) memcpy(next, b->data, b->length);
    if (n) memcpy(next + b->length, suffix, n);
    free(b->data);
    b->data = next;
    b->length += n;
    b->capacity = capacity;
    ++b->generation;
    return 1;
}

static int trial_reserve(TrialBuilder *b, size_t capacity) {
    return b->owner == b && (capacity <= b->capacity || trial_grow(b, capacity, NULL, 0));
}

static int trial_append(TrialBuilder *b, const char *bytes, size_t n) {
    if (b->owner != b || b->generation == SIZE_MAX || (n && !bytes) ||
        n >= SIZE_MAX - b->length) return 0;
    size_t need = b->length + n;
    if (need > b->capacity) {
        size_t capacity = b->capacity ? b->capacity : 32;
        while (capacity < need) capacity = capacity > SIZE_MAX / 2 ? need : capacity * 2;
        return trial_grow(b, capacity, bytes, n);
    }
    if (n) memmove(b->data + b->length, bytes, n);
    b->length = need;
    ++b->generation;
    return 1;
}

static int trial_append_borrow(TrialBuilder *b, TrialBorrow borrow) {
    return borrow.owner == b && b->owner == b && b->generation == borrow.generation &&
           trial_append(b, b->data, b->length);
}

static int trial_discard(TrialBuilder *b) {
    if (b->owner != b) return 0;
    free(b->data);
    *b = (TrialBuilder){0};
    return 1;
}

/* The V1 sink copies synchronously and reports failure before unwinding. */
static int trial_finish(TrialBuilder *b, const struct vo4_string_sink *out) {
    if (b->owner != b) return 0;
    int ok = out->append(out->context, b->data, b->length);
    trial_discard(b);
    return ok;
}
