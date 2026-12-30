#include <string.h>

#include <errno.h>
#include <limits.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <signal.h>
#endif
typedef enum {
    MEO_EMBED_OK, MEO_EMBED_BOUNDS, MEO_EMBED_LIMIT, MEO_EMBED_NO_MEMORY,
    MEO_EMBED_ITERATING, MEO_EMBED_MISSING, MEO_EMBED_CONSTRUCTING, MEO_EMBED_INVALID_WEAK
} MeoEmbedStatus;

static void meo_require_embedded(MeoEmbedStatus status) {
    if (status != MEO_EMBED_OK) {
        meo_out_of_memory("MEO embedded object allocation failed\n");
    }
}

/* Stage a fresh object and its optional weak result before publishing either. */
static MeoObject *meo_stage_child(const MeoTypeInfo *type, MeoWeakControl **weak) {
    MeoObject *child = meo_allocate_object(type);
    if (child && weak) {
        *weak = meo_weak_acquire(child);
        if (!*weak) {
            meo_destroy_subtree(child);
            return NULL;
        }
    }
    return child;
}

static void meo_commit_child(MeoObject *parent, MeoObject **slot, MeoObject *child) {
    MeoObject *old = *slot;
    meo_link_child(parent, child);
    *slot = child;
    if (old)
        meo_destroy_subtree(old);
}

static MeoEmbedStatus meo_embedded_create(MeoObject *parent, MeoObject **slot,
                                       const MeoTypeInfo *type) {
    MeoObject *child = meo_stage_child(type, NULL);
    if (!child)
        return MEO_EMBED_NO_MEMORY;
    meo_commit_child(parent, slot, child);
    return MEO_EMBED_OK;
}

static void meo_embedded_clear(MeoObject **slot) {
    MeoObject *child = *slot;
    *slot = NULL;
    if (child)
        meo_destroy_subtree(child);
}

typedef struct MeoNativeResource {
    MeoObject header;
    void *handle;
    void (*release)(void *);
    int64_t (*release_status)(void *);
    uint64_t view_epoch;
    /* Only open sibling resources participate. No additional owner. */
    struct MeoNativeResource *provider;
    size_t dependents;
#ifdef MEO_ASYNC_OPERATIONS
    MeoRuntimeState *runtime;
    struct MeoIoLifetime *lifetime;
#endif
} MeoNativeResource;

#ifdef MEO_ASYNC_OPERATIONS
static int meo_io_defer_release(MeoNativeResource *resource, void *handle);
static int meo_io_resource_busy(MeoNativeResource *resource);
#endif
static void meo_native_resource_require_idle(MeoObject *object) {
#ifdef MEO_ASYNC_OPERATIONS
    if (object && meo_io_resource_busy((MeoNativeResource *)object)) {
        fputs("MEO native resource has pending operations\n", stderr);
        meo_cleanup_and_exit();
    }
#else
    (void)object;
#endif
}

static void meo_native_resource_require_free(MeoObject *object) {
    if (object && ((MeoNativeResource *)object)->dependents) {
        fputs("MEO native resource has live dependents\n", stderr);
        meo_cleanup_and_exit();
    }
}

static void meo_native_resource_require_provider(MeoObject **provider, MeoObject *moving) {
    meo_native_resource_require_idle(moving);
    if (!provider) return;
    meo_native_resource_require_idle(*provider);
    if (!*provider || !((MeoNativeResource *)*provider)->handle || *provider == moving) {
        fputs("MEO native resource dependency must remain open\n", stderr);
        meo_cleanup_and_exit();
    }
}

/* The provider is an earlier field on the same object. Publish the dependent
   first in sibling order so postorder cleanup always drops it first. */
static void meo_native_resource_attach(MeoObject *object, MeoObject **provider) {
    if (!provider) return;
    MeoNativeResource *child = (MeoNativeResource *)object;
    if (!child->handle) return;
    MeoAllocation *node = meo_allocation(object);
    MeoAllocation *parent = node->links.parent;
#ifdef MEO_RUNTIME_VALIDATE
    if (!parent || meo_allocation(*provider)->links.parent != parent ||
        child->provider || !((MeoNativeResource *)*provider)->handle) abort();
#endif
    if (parent->links.first_child != node) {
        meo_unlink(node);
        meo_link_child(meo_payload(parent), object);
    }
    child->provider = (MeoNativeResource *)*provider;
    ++child->provider->dependents;
}

/* A tracked, closed owner must exist before calling C. Registration of
   the result (including NULL) cannot allocate or run user code. */
static void meo_native_resource_acquire(MeoNativeResource *resource, void *handle) {
    if (resource->handle) abort();
    /* A weak observation of an empty slot must not acquire access on refill. */
    if (handle && resource->header.weak_block && resource->view_epoch != UINT64_MAX)
        ++resource->view_epoch;
#ifdef MEO_ASYNC_OPERATIONS
    resource->runtime = meo_active_runtime;
#endif
    resource->handle = handle;
}
/* Close and native transfer invalidate views before any release callback.
   Saturation prevents identity reuse after arbitrary reacquisitions. */
static void *meo_native_resource_consumed(MeoNativeResource *resource) {
    void *handle = resource->handle;
    if (handle) {
        meo_native_resource_require_free((MeoObject *)resource);
        if (resource->provider) {
            --resource->provider->dependents;
            resource->provider = NULL;
        }
        resource->handle = NULL;
        if (resource->view_epoch != UINT64_MAX) ++resource->view_epoch;
#ifdef MEO_ASYNC_OPERATIONS
        if (resource->lifetime && meo_io_defer_release(resource, handle)) return NULL;
#endif
    }
    return handle;
}
/* All close paths consume once, before invoking the release binding. */
static MeoMaybeInt64 meo_native_resource_finish(MeoNativeResource *resource) {
    MeoMaybeInt64 result = {0};
    void *handle = meo_native_resource_consumed(resource);
    if (!handle) return result;
    if (resource->release_status) {
        result.present = 1;
        result.value = resource->release_status(handle);
    } else resource->release(handle);
    return result;
}
static void meo_native_resource_close(MeoNativeResource *resource) {
    (void)meo_native_resource_finish(resource);
}
static MeoMaybeInt64 meo_native_resource_close_status(MeoNativeResource *resource) {
    return meo_native_resource_finish(resource);
}

typedef struct {
    int posix;
#ifdef _WIN32
    DWORD windows;
#endif
} MeoReleaseErrors;

static MeoReleaseErrors meo_release_save(void) {
    MeoReleaseErrors state;
#ifdef _WIN32
    state.windows = GetLastError();
#endif
    state.posix = errno;
    return state;
}
static void meo_release_restore(MeoReleaseErrors state) {
    errno = state.posix;
#ifdef _WIN32
    SetLastError(state.windows);
#endif
}

/* Best effort without stdio allocation or a broken stderr pipe aborting cleanup. */
static void meo_release_write(const char *message, size_t length) {
#ifdef _WIN32
    DWORD written; HANDLE error = GetStdHandle(STD_ERROR_HANDLE);
    if (error && error != INVALID_HANDLE_VALUE) (void)WriteFile(error, message, (DWORD)length, &written, NULL);
#else
    sigset_t set, old, pending; int had_pending;
    if (sigemptyset(&set) || sigaddset(&set, SIGPIPE) || sigprocmask(SIG_BLOCK, &set, &old)) return;
    if (sigpending(&pending)) { (void)sigprocmask(SIG_SETMASK, &old, NULL); return; }
    had_pending = sigismember(&pending, SIGPIPE);
    if (had_pending < 0) { (void)sigprocmask(SIG_SETMASK, &old, NULL); return; }
    size_t offset = 0;
    while (offset < length) {
        ssize_t n = write(2, message + offset, length - offset);
        if (n > 0) { offset += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EPIPE && !had_pending && !sigpending(&pending) && sigismember(&pending, SIGPIPE) == 1) {
            int signal_number; (void)sigwait(&set, &signal_number);
        }
        break;
    }
    (void)sigprocmask(SIG_SETMASK, &old, NULL);
#endif
}

/* Fixed diagnostic labels, decimal status and optional unbounded path.
   No formatting library or heap storage on the mandatory cleanup path. */
static void meo_release_report(const char *label, int64_t code, const char *suffix,
                              const char *file, const char *directory, size_t length) {
    MeoReleaseErrors saved = meo_release_save();
    char line[192], digits[20];
    size_t n = 0, count = 0;
    uint64_t magnitude = code < 0 ? 0 - (uint64_t)code : (uint64_t)code;
    while (*label && n < sizeof(line) - 24) line[n++] = *label++;
    if (code < 0) line[n++] = '-';
    do { digits[count++] = (char)('0' + magnitude % 10); magnitude /= 10; } while (magnitude);
    while (count) line[n++] = digits[--count];
    while (*suffix && n < sizeof(line) - 2) line[n++] = *suffix++;
    if (file) {
        meo_release_write(line, n);
        meo_release_write(file, strlen(file));
        if (directory) {
            static const char location[] = " in directory of ";
            meo_release_write(location, sizeof(location) - 1);
            meo_release_write(directory, length);
        }
        n = 0;
    }
#ifdef _WIN32
    line[n++] = '\r';
#endif
    line[n++] = '\n';
    meo_release_write(line, n);
    meo_release_restore(saved);
}
static void meo_release_code(const char *label, int64_t code) {
    meo_release_report(label, code, ")", NULL, NULL, 0);
}
static void meo_native_resource_release(MeoObject *object) {
    static const char message[] = "MEO native resource release failed\n";
    MeoReleaseErrors saved = meo_release_save();
    MeoMaybeInt64 status = meo_native_resource_finish((MeoNativeResource *)object);
    if (status.present && status.value) meo_release_write(message, sizeof(message) - 1);
    meo_release_restore(saved);
}

static const MeoTypeInfo meo_native_resource_type = {
    sizeof(MeoNativeResource), meo_native_resource_release
};

static MeoNativeResource *meo_native_resource_new_status(MeoOwner *owner, void (*release)(void *), int64_t (*release_status)(void *)) {
    MeoNativeResource *resource = meo_new_owner(owner, &meo_native_resource_type);
    resource->release = release;
    resource->release_status = release_status;
    return resource;
}

static MeoNativeResource *meo_native_resource_new(MeoOwner *owner, void (*release)(void *)) {
    return meo_native_resource_new_status(owner, release, NULL);
}

/* Validate the source before releasing an existing destination. Closing
   the old generation may defer release, but never moves a busy handle. */
static void *meo_native_resource_borrow(MeoNativeResource *resource);
static void meo_native_resource_prepare_move(MeoObject *source, MeoOwner *destination) {
    MeoNativeResource *from = (MeoNativeResource *)source;
    MeoNativeResource *to = (MeoNativeResource *)destination->object;
    (void)meo_native_resource_borrow(from);
    meo_native_resource_require_idle(source);
    meo_native_resource_require_free(source);
#ifdef MEO_RUNTIME_VALIDATE
    if (!to || from == to || from->release != to->release || from->release_status != to->release_status)
        abort();
#endif
    if (to->handle) meo_native_resource_release(destination->object);
}

static void meo_native_resource_move_local(MeoOwner *source, MeoOwner *destination) {
    meo_native_resource_prepare_move(source->object, destination);
    MeoObject *object = source->object;
    source->object = destination->object;
    destination->object = object;
}

/* Replace a field with the caller's registered empty root, preserving identity. */
static void meo_native_resource_take_field(MeoObject *parent, MeoObject **slot, MeoOwner *destination) {
    meo_native_resource_prepare_move(*slot, destination);
    MeoObject *moved = *slot;
    MeoObject *empty = destination->object;
    meo_unlink(meo_allocation(moved));
    meo_link_child(parent, empty);
    *slot = empty;
    destination->object = moved;
}

static void meo_native_resource_prepare_field(MeoObject *parent, MeoObject **slot,
        void (*release)(void *), int64_t (*release_status)(void *)) {
    if (*slot) return;
    MeoNativeResource *resource = (MeoNativeResource *)meo_allocate_object(&meo_native_resource_type);
    if (!resource) { meo_out_of_memory("MEO object allocation failed\n"); }
    resource->release = release;
    resource->release_status = release_status;
    meo_link_child(parent, (MeoObject *)resource);
    *slot = (MeoObject *)resource;
}

/* Publish only after staging succeeds. No fallible operation may separate
   disarming the temporary root from linking the new child. */
static void meo_native_resource_commit_field(MeoObject *parent, MeoObject **slot, MeoOwner *staged, MeoObject **provider) {
    meo_native_resource_require_free(*slot);
    meo_native_resource_require_provider(provider, staged->object);
    meo_disarm_owner(staged);
    meo_commit_child(parent, slot, staged->object);
    meo_native_resource_attach(*slot, provider);
}
/* Resolve each access against both weak liveness and the original handle generation. */
static MeoNativeResource *meo_resource_target(MeoWeakControl *weak, uint64_t epoch) {
    MeoNativeResource *r = (MeoNativeResource *)meo_weak_target(weak);
    return r && epoch != UINT64_MAX && r->view_epoch == epoch ? r : NULL;
}

static MeoObject *meo_resource_parent(MeoObject *parent) {
    if (!parent) {
        fputs("MEO native resource receiver expired\n", stderr);
        meo_cleanup_and_exit();
    }
    return parent;
}
static void *meo_native_resource_borrow(MeoNativeResource *resource) {
    if (!resource || !resource->handle) {
        fputs("MEO native resource is closed\n", stderr);
        meo_cleanup_and_exit();
    }
#ifdef MEO_ASYNC_LIBRARY
    meo_native_resource_require_idle((MeoObject *)resource);
#endif
    return resource->handle;
}

static void meo_native_resource_local_to_field(MeoOwner *src, MeoObject *parent, MeoObject **slot, MeoObject **provider) {
    meo_native_resource_require_free(*slot);
    meo_native_resource_require_provider(provider, src->object);
    MeoNativeResource *resource = (MeoNativeResource *)src->object;
    (void)meo_native_resource_borrow(resource);
    meo_native_resource_prepare_field(parent, slot, resource->release, resource->release_status);
    MeoObject *retired = *slot;
    meo_native_resource_release(retired);
    meo_unlink(meo_allocation(retired));
    meo_link_child(parent, src->object);
    *slot = src->object;
    src->object = retired;
    meo_native_resource_attach(*slot, provider);
}

static void meo_native_resource_field_to_field(MeoObject **src, MeoObject *parent, MeoObject **dst, MeoObject **provider) {
    if (src == dst || (*src && *src == *dst)) {
        fputs("MEO overlapping native resource move\n", stderr);
        meo_cleanup_and_exit();
    }
    meo_native_resource_require_free(*src);
    meo_native_resource_require_free(*dst);
    meo_native_resource_require_provider(provider, *src);
    MeoObject *moved = *src;
    (void)meo_native_resource_borrow((MeoNativeResource *)moved);
    meo_unlink(meo_allocation(moved));
    *src = NULL;
    meo_commit_child(parent, dst, moved);
    meo_native_resource_attach(moved, provider);
}

typedef struct MeoNativeBuffer {
    MeoObject header;
    unsigned char *bytes;
    size_t length;
    uint64_t view_epoch;
} MeoNativeBuffer;

static void meo_native_buffer_release(MeoObject *object) {
    free(((MeoNativeBuffer *)object)->bytes);
}

static const MeoTypeInfo meo_native_buffer_type = {
    sizeof(MeoNativeBuffer), meo_native_buffer_release
};

static MeoNativeBuffer *meo_native_buffer_new(MeoOwner *owner, int64_t length) {
    if (length < 0 || (uint64_t)length > SIZE_MAX) {
        fputs("MEO native buffer size out of range\n", stderr);
        meo_cleanup_and_exit();
    }
    MeoNativeBuffer *buffer = meo_new_owner(owner, &meo_native_buffer_type);
    buffer->length = (size_t)length;
    buffer->bytes = calloc(buffer->length ? buffer->length : 1, 1);
    if (!buffer->bytes) {
        meo_out_of_memory("MEO native buffer allocation failed\n");
    }
    return buffer;
}

static void meo_native_buffer_replace(MeoNativeBuffer *buffer, unsigned char *bytes, size_t size) {
    if (buffer->view_epoch != UINT64_MAX) ++buffer->view_epoch;
    free(buffer->bytes);
    buffer->bytes = bytes;
    buffer->length = size;
}

/* Commit only after allocation succeeds; failure leaves all view identities intact. */
static int meo_native_buffer_try_resize(MeoNativeBuffer *buffer, size_t size) {
    if (size == buffer->length) return 1;
    unsigned char *bytes = calloc(size ? size : 1, 1);
    if (!bytes) return 0;
    size_t preserved = size < buffer->length ? size : buffer->length;
    if (preserved) memcpy(bytes, buffer->bytes, preserved);
    meo_native_buffer_replace(buffer, bytes, size);
    return 1;
}

static void meo_native_buffer_resize(MeoNativeBuffer *buffer, int64_t length) {
    if (length < 0 || (uint64_t)length > SIZE_MAX) {
        fputs("MEO native buffer size out of range\n", stderr);
        meo_cleanup_and_exit();
    }
    if (!meo_native_buffer_try_resize(buffer, (size_t)length)) {
        meo_out_of_memory("MEO native buffer allocation failed\n");
    }
}

static void meo_native_buffer_check(const MeoNativeBuffer *buffer, int64_t index) {
    if (index < 0 || (uint64_t)index >= buffer->length) {
        fputs("MEO native buffer index out of bounds\n", stderr);
        meo_cleanup_and_exit();
    }
}

static int64_t meo_native_buffer_get(const MeoNativeBuffer *buffer, int64_t index) {
    meo_native_buffer_check(buffer, index);
    return buffer->bytes[(size_t)index];
}

static void meo_native_buffer_set(MeoNativeBuffer *buffer, int64_t index, int64_t value) {
    meo_native_buffer_check(buffer, index);
    if ((uint64_t)value > UINT8_MAX) {
        fputs("MEO native buffer byte out of range\n", stderr);
        meo_cleanup_and_exit();
    }
    buffer->bytes[(size_t)index] = (unsigned char)value;
}

/* Views retain only a weak control, never a storage address or owner slot. */
typedef struct MeoNativeView {
    MeoObject header;
    MeoWeakControl *backing;
    uint64_t epoch;
    size_t offset, length;
    int resource, readonly;
} MeoNativeView;

static void meo_native_view_failure(void) {
    fputs("MEO native view invalid, read-only, or out of bounds\n", stderr);
    meo_cleanup_and_exit();
}
static void meo_native_view_release(MeoObject *object) {
    meo_weak_release(((MeoNativeView *)object)->backing);
}
#ifdef MEO_RUNTIME_VALIDATE
static void meo_native_view_visit(MeoObject *object, MeoWeakReferenceVisitor visit) {
    visit(((MeoNativeView *)object)->backing);
}
#endif
static const MeoTypeInfo meo_native_view_type = {
    sizeof(MeoNativeView), meo_native_view_release, NULL
#ifdef MEO_RUNTIME_VALIDATE
    , meo_native_view_visit
#endif
};
static MeoNativeView *meo_native_view_new(MeoOwner *owner, MeoObject *backing,
        int resource, int readonly, int64_t offset, int64_t count) {
    if (!backing || offset < 0 || count < 0 || (uint64_t)offset > SIZE_MAX ||
        (uint64_t)count > SIZE_MAX - (size_t)offset || count > INT64_MAX - offset)
        meo_native_view_failure();
    uint64_t epoch;
    if (resource) {
        MeoNativeResource *r = (MeoNativeResource *)backing;
        if (!r->handle) meo_native_view_failure();
        uintptr_t base = (uintptr_t)meo_native_resource_borrow(r);
        if ((uint64_t)offset > UINTPTR_MAX - base ||
            (uint64_t)count > UINTPTR_MAX - base - (size_t)offset)
            meo_native_view_failure();
        epoch = r->view_epoch;
    } else {
        MeoNativeBuffer *b = (MeoNativeBuffer *)backing;
        if (!b->bytes || (uint64_t)offset > b->length ||
            (uint64_t)count > b->length - (size_t)offset) meo_native_view_failure();
        epoch = b->view_epoch;
    }
    if (epoch == UINT64_MAX) meo_native_view_failure();
    MeoNativeView *view = meo_new_owner(owner, &meo_native_view_type);
    view->backing = meo_weak_from_owner(backing);
    view->epoch = epoch; view->offset = (size_t)offset; view->length = (size_t)count;
    view->resource = resource; view->readonly = readonly;
    return view;
}
static unsigned char *meo_native_view_check(MeoNativeView *view, int64_t index, int write) {
    MeoObject *backing = meo_weak_target(view->backing);
    if (!backing || index < 0 || (uint64_t)index >= view->length || (write && view->readonly))
        meo_native_view_failure();
    unsigned char *bytes;
    if (view->resource) {
        MeoNativeResource *r = (MeoNativeResource *)backing;
        if (!r->handle || r->view_epoch != view->epoch) meo_native_view_failure();
        /* A view can predate a worker borrowing the same generation. */
        bytes = meo_native_resource_borrow(r);
    } else {
        MeoNativeBuffer *b = (MeoNativeBuffer *)backing;
        if (!b->bytes || b->view_epoch != view->epoch || view->offset > b->length ||
            view->length > b->length - view->offset) meo_native_view_failure();
        bytes = b->bytes;
    }
    return bytes + view->offset + (size_t)index;
}
static int64_t meo_native_view_get(MeoNativeView *view, int64_t index) {
    return *meo_native_view_check(view, index, 0);
}
static void meo_native_view_set(MeoNativeView *view, int64_t index, int64_t value) {
    unsigned char *byte = meo_native_view_check(view, index, 1);
    if ((uint64_t)value > UINT8_MAX) meo_native_view_failure();
    *byte = (unsigned char)value;
}

/* The caller guarantees the native range is alive, accessible and not concurrently mutated. */
static void meo_native_pointer_copy_check(const void *pointer, const MeoNativeBuffer *buffer,
        int64_t offset, int64_t native_offset, int64_t bound, int64_t count) {
    if (offset < 0 || native_offset < 0 || bound < 0 || count < 0 ||
        (uint64_t)bound > SIZE_MAX || (uint64_t)offset > buffer->length ||
        (uint64_t)count > buffer->length - (size_t)offset ||
        native_offset > bound || count > bound - native_offset || (!pointer && count)) {
        fputs("MEO native pointer copy range out of bounds\n", stderr);
        meo_cleanup_and_exit();
    }
}

static void meo_native_pointer_copy_to_buffer(const void *pointer, MeoNativeBuffer *buffer,
        int64_t offset, int64_t native_offset, int64_t bound, int64_t count) {
    meo_native_pointer_copy_check(pointer, buffer, offset, native_offset, bound, count);
    if (count) memmove(buffer->bytes + (size_t)offset,
                       (const unsigned char *)pointer + (size_t)native_offset, (size_t)count);
}

static void meo_native_pointer_copy_from_buffer(void *pointer, const MeoNativeBuffer *buffer,
        int64_t offset, int64_t native_offset, int64_t bound, int64_t count) {
    meo_native_pointer_copy_check(pointer, buffer, offset, native_offset, bound, count);
    if (count) memmove((unsigned char *)pointer + (size_t)native_offset,
                       buffer->bytes + (size_t)offset, (size_t)count);
}

typedef struct MeoEmbeddedList {
    MeoObject header;
    const MeoTypeInfo *element_type;
    MeoObject **items;
    unsigned char *storage;
    size_t element_size;
    void (*drop_element)(void *);
    size_t count, capacity;
    size_t active_iterators;
    MeoOwner *iterators;
    uint64_t version;
} MeoEmbeddedList;

static void meo_require_list(MeoEmbedStatus status) {
    if (status == MEO_EMBED_NO_MEMORY) meo_out_of_memory("MEO embedded list allocation failed\n");
    if (status == MEO_EMBED_OK)
        return;
    fputs(status == MEO_EMBED_BOUNDS ? "MEO list index out of bounds\n" :
          status == MEO_EMBED_ITERATING ? "MEO cannot structurally modify a list during iteration\n" :
          status == MEO_EMBED_INVALID_WEAK ? "MEO cannot insert a null or expired weak reference\n" :
          status == MEO_EMBED_LIMIT ? "MEO list limit exceeded\n" :
          "MEO embedded list allocation failed\n", stderr);
    meo_cleanup_and_exit();
}

static void meo_unlink_iterator(MeoOwner *entry) {
    *entry->iterator_previous = entry->iterator_next;
    if (entry->iterator_next)
        entry->iterator_next->iterator_previous = entry->iterator_previous;
}

static void meo_link_iterator(MeoOwner **head, MeoOwner *entry, size_t *position) {
    entry->iterator_position = position;
    entry->iterator_next = *head;
    entry->iterator_previous = head;
    if (*head)
        (*head)->iterator_previous = &entry->iterator_next;
    *head = entry;
}

/* The hidden weak slot owns this registration. Destruction clears the
   weak target, so cleanup never follows links into a dead source. */
static void meo_end_source_iteration(MeoObject *object, MeoOwner *entry) {
    meo_unlink_iterator(entry);
    if (!object->weak_block->source_iterators)
        --meo_active_runtime->iterated_sources;
}
enum { MEO_SOURCE_ACTIVE, MEO_SOURCE_SNAPSHOT, MEO_SOURCE_PAIRED, MEO_SOURCE_INVALID };
static void meo_begin_source_iteration(MeoOwner *entry, MeoWeakControl **slot) {
    meo_track_weak(entry, slot);
    if (meo_weak_target(*slot)) {
        if (!(*slot)->source_iterators)
            ++meo_active_runtime->iterated_sources;
        meo_link_iterator(&(*slot)->source_iterators, entry, NULL);
        entry->end_observation = meo_end_source_iteration;
    }
}
static MeoOwner *meo_source_iterators(MeoObject *object) {
    return object && object->weak_block ? object->weak_block->source_iterators : NULL;
}
/* A structural change to owned storage affects every enclosing source.
   Follow ownership only. An unrelated weak observer has no such rights. */
static int meo_iterated_parent(MeoObject *object, int expire, int paired_only) {
    if (!meo_active_runtime->iterated_sources || !object || !object->type) return 0;
    for (MeoAllocation *p = meo_allocation(object)->links.parent; p; p = p->links.parent) {
        MeoOwner *entry = meo_source_iterators(meo_payload(p));
        if (paired_only)
            while (entry && entry->source_state != MEO_SOURCE_PAIRED) entry = entry->iterator_next;
        if (entry && !expire) return 1;
        /* Automatic weak removal must never fail or invoke user code.
           Existing cursors stop at the next boundary. New ones start fresh. */
        for (; entry; entry = entry->iterator_next)
            entry->source_state = MEO_SOURCE_INVALID;
    }
    return 0;
}
typedef enum { MEO_WRITE_FIELD, MEO_WRITE_VALUE, MEO_WRITE_STRUCTURAL } MeoSourceWrite;
static void meo_check_source_write(MeoObject *object, MeoWeakControl *staged, MeoSourceWrite kind) {
    MeoOwner *guard = meo_source_iterators(object);
    if (kind == MEO_WRITE_VALUE)
        while (guard && guard->source_state == MEO_SOURCE_SNAPSHOT) guard = guard->iterator_next;
    if (guard || meo_iterated_parent(object, 0, kind != MEO_WRITE_STRUCTURAL)) {
        meo_weak_release(staged);
        fputs("MEO cannot modify an active iterable source\n", stderr);
        meo_cleanup_and_exit();
    }
}
static int meo_list_iterating(MeoEmbeddedList *list) {
    return list->active_iterators || meo_iterated_parent(&list->header, 0, 0);
}
static void meo_adjust_iterators(MeoOwner *entry, size_t index) {
    for (; entry; entry = entry->iterator_next)
        if (*entry->iterator_position > index)
            --*entry->iterator_position;
}

static void meo_list_end_iteration(MeoObject *object, MeoOwner *entry) {
    --((MeoEmbeddedList *)object)->active_iterators;
    meo_unlink_iterator(entry);
}

static void meo_list_begin_iteration(MeoOwner *entry, MeoWeakControl **slot, size_t *position) {
    MeoEmbeddedList *list = (MeoEmbeddedList *)meo_weak_target(*slot);
    meo_track_weak(entry, slot);
    if (list) {
        if (list->active_iterators == SIZE_MAX)
            meo_require_list(MEO_EMBED_LIMIT);
        ++list->active_iterators;
        meo_link_iterator(&list->iterators, entry, position);
        entry->end_observation = meo_list_end_iteration;
    }
}

static size_t meo_list_index(int64_t index) {
    if (index < 0 || (uint64_t)index > SIZE_MAX)
        meo_require_list(MEO_EMBED_BOUNDS);
    return (size_t)index;
}

/* Borrowed solely for immediate lowering to weak access or a counted handle. */
static MeoObject *meo_list_at(MeoEmbeddedList *list, int64_t index) {
    size_t position = meo_list_index(index);
    if (position >= list->count)
        meo_require_list(MEO_EMBED_BOUNDS);
    return list->items[position];
}

static int64_t meo_list_count(const MeoEmbeddedList *list) {
    if (list->count > INT64_MAX)
        meo_require_list(MEO_EMBED_LIMIT);
    return (int64_t)list->count;
}

static size_t meo_list_element_size(const MeoEmbeddedList *list) {
    return list->element_size ? list->element_size : sizeof(*list->items);
}

static size_t meo_list_max_capacity(const MeoEmbeddedList *list) {
    size_t maximum = SIZE_MAX / meo_list_element_size(list);
    return maximum > INT64_MAX ? (size_t)INT64_MAX : maximum;
}

static size_t meo_list_growth_capacity(const MeoEmbeddedList *list) {
    size_t maximum = meo_list_max_capacity(list);
    if (!list->capacity)
        return maximum < 4 ? maximum : 4;
    return list->capacity > maximum / 2 ? maximum : list->capacity * 2;
}

/* Copy only live slots. Ownership changes only when the new buffer is installed. */
static void *meo_list_copy_buffer(const MeoEmbeddedList *list, size_t capacity) {
    size_t size = meo_list_element_size(list);
    void *grown = malloc(capacity * size);
    if (grown && list->count) {
        const void *old = list->element_size ? (const void *)list->storage : (const void *)list->items;
        memcpy(grown, old, list->count * size);
    }
    return grown;
}

static void meo_list_install_buffer(MeoEmbeddedList *list, void *grown, size_t capacity) {
    if (list->element_size) {
        free(list->storage);
        list->storage = grown;
    } else {
        free(list->items);
        list->items = grown;
    }
    list->capacity = capacity;
}

static MeoEmbedStatus meo_list_reserve(MeoEmbeddedList *list, int64_t minimum) {
#ifdef MEO_STRING_LIST_VIEW
    if (meo_string_list_source == list) return MEO_EMBED_ITERATING;
#endif
    if (minimum < 0 || (uint64_t)minimum > meo_list_max_capacity(list))
        return MEO_EMBED_LIMIT;
    size_t capacity = (size_t)minimum;
    if (capacity <= list->capacity)
        return MEO_EMBED_OK;
    void *grown = meo_list_copy_buffer(list, capacity);
    if (!grown)
        return MEO_EMBED_NO_MEMORY;
    meo_list_install_buffer(list, grown, capacity);
    return MEO_EMBED_OK;
}

/* Exchange live values, never the allocations backing the lists. Only
   the shorter list can need growth. Finish all failing work first. */
static void meo_list_swap_values(MeoEmbeddedList *a, MeoEmbeddedList *b) {
    if (!b) meo_require_list(MEO_EMBED_INVALID_WEAK);
    if (meo_list_iterating(a) || meo_list_iterating(b)) meo_require_list(MEO_EMBED_ITERATING);
#ifdef MEO_STRING_LIST_VIEW
    if (meo_string_list_source == a || meo_string_list_source == b) meo_require_list(MEO_EMBED_ITERATING);
#endif
    if (a == b) return;
    if (a->version == UINT64_MAX || b->version == UINT64_MAX) meo_require_list(MEO_EMBED_LIMIT);
    MeoEmbeddedList *small = a->count <= b->count ? a : b;
    MeoEmbeddedList *large = small == a ? b : a;
    size_t common = small->count, total = large->count, size = small->element_size;
    meo_require_list(meo_list_reserve(small, (int64_t)total));
    for (size_t i = 0; i < common * size; ++i) {
        unsigned char byte = small->storage[i];
        small->storage[i] = large->storage[i];
        large->storage[i] = byte;
    }
    if (common < total) {
        size_t tail = (total - common) * size;
        memcpy(small->storage + common * size, large->storage + common * size, tail);
        memset(large->storage + common * size, 0, tail);
    }
    small->count = total;
    large->count = common;
    ++a->version;
    ++b->version;
}

static void meo_list_release_storage(MeoEmbeddedList *list) {
    if (list->drop_element)
        for (size_t i = 0; i < list->count; ++i)
            list->drop_element(list->storage + i * list->element_size);
    free(list->storage);
    free(list->items);
    list->storage = NULL;
    list->items = NULL;
    list->count = list->capacity = 0;
}

static void meo_list_release_fields(MeoObject *header) {
    meo_list_release_storage((MeoEmbeddedList *)header);
}

static const MeoTypeInfo meo_embedded_list_type = {
    sizeof(MeoEmbeddedList), meo_list_release_fields
};

static MeoEmbeddedList *meo_list_new_owner(MeoOwner *owner, const MeoTypeInfo *element_type) {
    MeoEmbeddedList *list = meo_new_owner(owner, &meo_embedded_list_type);
    list->element_type = element_type;
    return list;
}

static MeoEmbedStatus meo_list_create_field(MeoObject *parent, MeoObject **slot,
                                         const MeoTypeInfo *element_type) {
    MeoEmbeddedList *list = (MeoEmbeddedList *)meo_allocate_object(&meo_embedded_list_type);
    if (!list)
        return MEO_EMBED_NO_MEMORY;
    list->element_type = element_type;
    meo_commit_child(parent, slot, &list->header);
    return MEO_EMBED_OK;
}

/* A list slot moves with its buffer. Map entries are independently allocated. */
struct MeoWeakEntry {
    MeoWeakControl *block;
    MeoEmbeddedList *list;
    size_t index;
    MeoWeakEntry **map_slot;
    void *collection;
    void *map_entry;
    void (*expire)(MeoWeakEntry *);
    MeoWeakEntry *next, **previous_link;
    #ifdef MEO_RUNTIME_VALIDATE
    MeoWeakEntry *debug_previous, *debug_next, *debug_chain;
    #endif
};

#ifdef MEO_RUNTIME_VALIDATE
static int meo_debug_has_weak_entry(const MeoWeakEntry *candidate) {
    size_t bucket = meo_debug_bucket((uintptr_t)candidate);
    for (MeoWeakEntry *entry = meo_active_runtime->debug_index->entries[bucket]; entry;
         entry = entry->debug_chain)
        if (entry == candidate) return 1;
    return 0;
}
static void meo_debug_register_weak_entry(MeoWeakEntry *entry) {
    entry->debug_previous = NULL;
    entry->debug_next = meo_debug_weak_entries;
    if (meo_debug_weak_entries)
        meo_debug_weak_entries->debug_previous = entry;
    meo_debug_weak_entries = entry;
    ++meo_debug_live_weak_entries;
}
static void meo_debug_unregister_weak_entry(MeoWeakEntry *entry) {
    if (entry->debug_previous)
        entry->debug_previous->debug_next = entry->debug_next;
    else if (meo_debug_weak_entries == entry)
        meo_debug_weak_entries = entry->debug_next;
    else
        meo_debug_fail("weak collection entry missing from registry");
    if (entry->debug_next)
        entry->debug_next->debug_previous = entry->debug_previous;
    if (!meo_debug_live_weak_entries)
        meo_debug_fail("weak collection entry count underflow");
    --meo_debug_live_weak_entries;
}
#endif

static void meo_weak_entries_invalidate(MeoWeakControl *block) {
    while (block->collection_entries) {
        MeoWeakEntry *entry = block->collection_entries;
        block->collection_entries = entry->next;
        if (entry->next)
            entry->next->previous_link = &block->collection_entries;
        #ifdef MEO_RUNTIME_VALIDATE
        meo_debug_unregister_weak_entry(entry);
        block->debug_invalidating = 1;
        #endif
        if (entry->expire) {
            entry->expire(entry);
        } else {
            MeoEmbeddedList *list = entry->list;
            size_t index = entry->index;
            MeoWeakEntry **items = (MeoWeakEntry **)list->storage;
            meo_iterated_parent(&list->header, 1, 0);
            meo_adjust_iterators(list->iterators, index);
            --list->count;
            memmove(items + index, items + index + 1, (list->count - index) * sizeof(*items));
            items[list->count] = NULL;
            for (size_t i = index; i < list->count; ++i)
                if (items[i]) items[i]->index = i;
        }
        #ifdef MEO_RUNTIME_VALIDATE
        block->debug_invalidating = 0;
        #endif
        free(entry);
        /* This entry keeps the block alive while its callback unlinks other entries. */
        int last = block->collection_entries == NULL;
        meo_weak_release(block);
        if (last) return;
    }
}

static void meo_weak_entry_drop(void *slot) {
    MeoWeakEntry *entry = *(MeoWeakEntry **)slot;
    if (!entry)
        return;
    *entry->previous_link = entry->next;
    if (entry->next)
        entry->next->previous_link = entry->previous_link;
    #ifdef MEO_RUNTIME_VALIDATE
    meo_debug_unregister_weak_entry(entry);
    #endif
    meo_weak_release(entry->block);
    free(entry);
}

static void meo_weak_entry_link(MeoWeakEntry *entry, MeoWeakControl **owned,
                               MeoEmbeddedList *list, size_t index, MeoWeakEntry **map_slot) {
    if (entry) {
        MeoWeakControl *block = *owned;
        *entry = (MeoWeakEntry){.block = block, .list = list, .index = index, .map_slot = map_slot,
                               .next = block->collection_entries, .previous_link = &block->collection_entries};
        if (entry->next)
            entry->next->previous_link = &entry->next;
        block->collection_entries = entry;
        #ifdef MEO_RUNTIME_VALIDATE
        meo_debug_register_weak_entry(entry);
        #endif
    } else {
        meo_weak_release(*owned);
    }
    *owned = NULL;
}

#ifdef MEO_RUNTIME_VALIDATE
static void meo_debug_check_owner(MeoOwner *owner, int stable_state) {
    if (owner->object) {
        meo_debug_require(meo_debug_has_object(owner->object),
                         "owner points to a non-live object");
        if (stable_state) {
            MeoAllocation *node = meo_allocation(owner->object);
            meo_debug_require(!node->links.parent, "strong owner is not an ownership root");
            meo_debug_require(!node->links.debug_owned, "object has multiple strong owners");
            node->links.debug_owned = 1;
        }
    }
    if (owner->weak_slot && *owner->weak_slot)
        meo_debug_require(meo_debug_has_weak_control(*owner->weak_slot),
                         "owner points to an unregistered weak control block");
    if (stable_state && owner->weak_slot)
        meo_debug_count_weak_reference(*owner->weak_slot);
    if (stable_state && owner->visit_value)
        owner->visit_value(owner->value_slot, meo_debug_count_weak_reference);
}

/* Index the registries before examining any cross-links. Every registry
   walk is bounded even on unstable states. Collisions use exact pointer
   equality. Validation never allocates, including under fault injection. */
static void meo_debug_build_index(MeoDebugIndex *index, int stable_state) {
    size_t count = 0;
    for (MeoAllocation *node = meo_debug_allocations; node; node = node->links.debug_next) {
        if (++count > meo_debug_live_allocations)
            meo_debug_fail("object allocation registry contains a cycle");
        size_t bucket = meo_debug_bucket((uintptr_t)node);
        node->links.debug_chain = index->allocations[bucket];
        index->allocations[bucket] = node;
    }
    count = 0;
    for (MeoWeakControl *block = meo_debug_weak_controls; block; block = block->debug_next) {
        if (++count > meo_debug_live_weak_controls)
            meo_debug_fail("weak control registry contains a cycle");
        size_t bucket = meo_debug_bucket((uintptr_t)block);
        block->debug_chain = index->controls[bucket];
        index->controls[bucket] = block;
        if (stable_state) block->debug_reference_count = 0;
    }
    meo_debug_require(count == meo_debug_live_weak_controls,
                     "live weak control block count is inconsistent");
    count = 0;
    for (MeoWeakEntry *entry = meo_debug_weak_entries; entry; entry = entry->debug_next) {
        if (++count > meo_debug_live_weak_entries)
            meo_debug_fail("weak collection entry registry contains a cycle");
        size_t bucket = meo_debug_bucket((uintptr_t)entry);
        entry->debug_chain = index->entries[bucket];
        index->entries[bucket] = entry;
    }
}

static void meo_validate_runtime(int stable_state) {
    size_t allocation_count = 0;
    MeoAllocation *previous_allocation = NULL;
    if (stable_state) {
        meo_debug_require(!meo_invalidating_subtree, "subtree invalidation at stable state");
        meo_debug_require(!meo_pending_expirations, "pending expiration at stable state");
    }
    MeoDebugIndex index = {0};
    meo_debug_build_index(&index, stable_state);
    meo_active_runtime->debug_index = &index;
    for (MeoAllocation *node = meo_debug_allocations; node; node = node->links.debug_next) {
        if (++allocation_count > meo_debug_live_allocations)
            meo_debug_fail("object allocation registry contains a cycle");
        meo_debug_require(node->links.debug_previous == previous_allocation,
                         "object allocation registry links are inconsistent");
        MeoObject *object = meo_payload(node);
        if (stable_state)
            meo_debug_require(!node->links.pending, "pending object at stable state");
        meo_debug_require(object->type && object->type->size >= sizeof(*object),
                         "live object has invalid type metadata");
        if (stable_state) {
            node->links.debug_owned = 0;
            meo_visit_collection_values(object, meo_debug_count_weak_reference);
            for (const MeoTypeInfo *type = object->type; type; type = type->base_type)
                if (type->visit_weak_references)
                    type->visit_weak_references(object, meo_debug_count_weak_reference);
        }
        if (!node->links.parent)
            meo_debug_require(!node->links.previous && !node->links.next,
                             "ownership root has sibling links");
        size_t children = 0;
        MeoAllocation *previous_child = NULL;
        for (MeoAllocation *child = node->links.first_child; child; child = child->links.next) {
            meo_debug_require(meo_debug_has_allocation(child),
                             "owned child is not live");
            if (++children > meo_debug_live_allocations)
                meo_debug_fail("ownership child list contains a cycle");
            meo_debug_require(child->links.parent == node &&
                             child->links.previous == previous_child,
                             "parent/child ownership links are inconsistent");
            previous_child = child;
        }
        if (object->weak_block) {
            meo_debug_require(meo_debug_has_weak_control(object->weak_block),
                             "object points to an unregistered weak control block");
            meo_debug_require(object->weak_block->object == object,
                             "object and weak control block disagree");
        }
        previous_allocation = node;
    }
    meo_debug_require(allocation_count == meo_debug_live_allocations,
                     "live object allocation count is inconsistent");
    /* Child chains and their back-links are now checked. A walk from
       every root visits each reachable allocation once. A detached cycle
       or a missing child link leaves the total short. No stack or heap. */
    size_t reached = 0;
    for (MeoAllocation *root = meo_debug_allocations; root; root = root->links.debug_next) {
        if (root->links.parent) continue;
        MeoAllocation *node = root;
        while (node) {
            meo_debug_require(++reached <= allocation_count, "ownership traversal repeated a node");
            if (node->links.first_child) {
                node = node->links.first_child;
                continue;
            }
            while (node && !node->links.next) node = node->links.parent;
            if (node) node = node->links.next;
        }
    }
    meo_debug_require(reached == allocation_count, "object unreachable from ownership roots");
    MeoDebugOwnerStack active_stack = {meo_owners, meo_debug_suspended_owner_stacks};
    MeoDebugOwnerStack *slow_stack = active_stack.next, *fast_stack = active_stack.next;
    while (fast_stack && fast_stack->next) {
        slow_stack = slow_stack->next;
        fast_stack = fast_stack->next->next;
        meo_debug_require(slow_stack != fast_stack, "suspended owner stack registry contains a cycle");
    }
    for (MeoDebugOwnerStack *stack = &active_stack; stack; stack = stack->next) {
        MeoOwner *slow = stack->owners, *fast = stack->owners;
        while (fast && fast->previous) {
            slow = slow->previous;
            fast = fast->previous->previous;
            meo_debug_require(slow != fast, "cleanup owner stack contains a cycle");
        }
    }
    for (MeoDebugOwnerStack *stack = &active_stack; stack; stack = stack->next) {
        for (MeoOwner *owner = stack->owners; owner; owner = owner->previous) {
            for (MeoDebugOwnerStack *other_stack = stack->next; other_stack; other_stack = other_stack->next)
                for (MeoOwner *other = other_stack->owners; other; other = other->previous)
                    meo_debug_require(owner != other, "cleanup owner occurs on multiple stacks");
            meo_debug_check_owner(owner, stable_state);
        }
    }
    MeoOwner *slow_static = meo_static_owners, *fast_static = meo_static_owners;
    while (fast_static && fast_static->static_next) {
        slow_static = slow_static->static_next;
        fast_static = fast_static->static_next->static_next;
        meo_debug_require(slow_static != fast_static, "static owner registry contains a cycle");
    }
    for (MeoOwner *owner = meo_static_owners; owner; owner = owner->static_next) {
        for (MeoDebugOwnerStack *stack = &active_stack; stack; stack = stack->next)
            for (MeoOwner *other = stack->owners; other; other = other->previous)
                meo_debug_require(other != owner, "cleanup owner also occurs in static registry");
        meo_debug_check_owner(owner, stable_state);
    }
    size_t weak_control_count = 0, linked_entry_count = 0, iterated_sources = 0;
    MeoWeakControl *previous_control = NULL;
    for (MeoWeakControl *block = meo_debug_weak_controls; block; block = block->debug_next) {
        if (++weak_control_count > meo_debug_live_weak_controls)
            meo_debug_fail("weak control registry contains a cycle");
        meo_debug_require(block->debug_previous == previous_control && block->weak_count,
                         "weak control registry or reference count is invalid");
        meo_debug_require(!block->debug_invalidating || (!stable_state && !block->object),
                         "weak control invalidation state is inconsistent");
        if (block->object) {
            meo_debug_require(meo_debug_has_object(block->object),
                             "weak control block points to a non-live object");
            meo_debug_require(block->object->weak_block == block,
                             "weak control block and object disagree");
        } else {
            meo_debug_require(!block->collection_entries || block->debug_invalidating,
                             "expired weak control block retains collection entries");
        }
        if (block->source_iterators) ++iterated_sources;
        MeoOwner **link = &block->source_iterators;
        size_t observers = 0;
        for (MeoOwner *guard = *link; guard; guard = guard->iterator_next) {
            meo_debug_require(block->object && ++observers <= block->weak_count &&
                             guard->iterator_previous == link && guard->weak_slot &&
                             *guard->weak_slot == block && guard->end_observation == meo_end_source_iteration,
                             "invalid iterable source registration");
            link = &guard->iterator_next;
        }
        size_t entries_for_block = 0;
        MeoWeakEntry **expected_previous_link = &block->collection_entries;
        for (MeoWeakEntry *entry = block->collection_entries; entry; entry = entry->next) {
            meo_debug_require(meo_debug_has_weak_entry(entry),
                             "weak control block links an unregistered collection entry");
            if (++entries_for_block > block->weak_count)
                meo_debug_fail("weak collection entries exceed the weak reference count");
            meo_debug_require(entry->block == block && entry->previous_link == expected_previous_link &&
                             *expected_previous_link == entry,
                             "weak collection entry links are inconsistent");
            if (stable_state)
                meo_debug_count_weak_reference(block);
            if (entry->next) {
                meo_debug_require(meo_debug_has_weak_entry(entry->next),
                                 "next weak collection entry is not registered");
                meo_debug_require(entry->next->previous_link == &entry->next,
                                 "weak collection entry backlink is inconsistent");
            }
            if (entry->map_slot) {
                meo_debug_require(!entry->list && *entry->map_slot == entry,
                                 "weak map entry slot is inconsistent");
            } else {
                meo_debug_require(entry->list && meo_debug_has_object(&entry->list->header),
                                 "weak list entry points to a non-live list");
                meo_debug_require(entry->list->element_size == sizeof(MeoWeakEntry *) &&
                                 entry->list->drop_element == meo_weak_entry_drop &&
                                 entry->index < entry->list->count && entry->list->storage,
                                 "weak list entry has invalid storage metadata");
                meo_debug_require(((MeoWeakEntry **)entry->list->storage)[entry->index] == entry,
                                 "weak list slot does not point back to its entry");
            }
            ++linked_entry_count;
            expected_previous_link = &entry->next;
        }
        meo_debug_require(entries_for_block <= block->weak_count,
                         "weak reference count is smaller than its collection entry count");
        if (stable_state)
            meo_debug_require(block->debug_reference_count == block->weak_count,
                             "weak reference count does not match live weak handles");
        previous_control = block;
    }
    meo_debug_require(weak_control_count == meo_debug_live_weak_controls,
                     "live weak control block count is inconsistent");
    meo_debug_require(iterated_sources == meo_active_runtime->iterated_sources,
                     "iterable source count is inconsistent");
    size_t weak_entry_count = 0;
    MeoWeakEntry *previous_entry = NULL;
    for (MeoWeakEntry *entry = meo_debug_weak_entries; entry; entry = entry->debug_next) {
        if (++weak_entry_count > meo_debug_live_weak_entries)
            meo_debug_fail("weak collection entry registry contains a cycle");
        meo_debug_require(entry->debug_previous == previous_entry &&
                         meo_debug_has_weak_control(entry->block),
                         "weak collection entry registry is inconsistent");
        previous_entry = entry;
    }
    meo_debug_require(weak_entry_count == meo_debug_live_weak_entries &&
                     linked_entry_count == weak_entry_count,
                     "weak collection entry counts are inconsistent");
    meo_active_runtime->debug_index = NULL;
}
#endif

static void meo_list_drop_text(void *slot) {
    meo_string_release(slot);
}

static void meo_list_drop_maybe_text(void *slot) {
    meo_string_release(&((MeoMaybeString *)slot)->value);
}

static void meo_list_configure_storage(MeoEmbeddedList *list, size_t size, void (*drop)(void *)) {
    list->element_size = size;
    list->drop_element = drop;
}

static MeoEmbeddedList *meo_list_new_stored(MeoOwner *owner, size_t size, void (*drop)(void *)) {
    MeoEmbeddedList *list = meo_list_new_owner(owner, NULL);
    meo_list_configure_storage(list, size, drop);
    return list;
}

static MeoEmbedStatus meo_list_create_stored(MeoObject *parent, MeoObject **slot,
                                          size_t size, void (*drop)(void *)) {
    MeoEmbedStatus status = meo_list_create_field(parent, slot, NULL);
    if (status == MEO_EMBED_OK)
        meo_list_configure_storage((MeoEmbeddedList *)*slot, size, drop);
    return status;
}

static void *meo_list_stored_at(MeoEmbeddedList *list, size_t index) {
    if (index >= list->count)
        meo_require_list(MEO_EMBED_BOUNDS);
    return list->storage + index * list->element_size;
}

static void meo_list_reindex_weak(MeoEmbeddedList *list, size_t start) {
    if (list->drop_element != meo_weak_entry_drop)
        return;
    MeoWeakEntry **entries = (MeoWeakEntry **)list->storage;
    for (size_t i = start; i < list->count; ++i)
        if (entries[i])
            entries[i]->index = i;
}

static MeoEmbedStatus meo_list_insert_stored(MeoEmbeddedList *list, size_t index, const void *value) {
    if (meo_list_iterating(list))
        return MEO_EMBED_ITERATING;
    if (index > list->count)
        return MEO_EMBED_BOUNDS;
    if (list->count == meo_list_max_capacity(list) || list->version == UINT64_MAX)
        return MEO_EMBED_LIMIT;
    if (list->count == list->capacity) {
        MeoEmbedStatus status = meo_list_reserve(list, (int64_t)meo_list_growth_capacity(list));
        if (status != MEO_EMBED_OK)
            return status;
    }
    unsigned char *slot = list->storage + index * list->element_size;
    if (index < list->count)
        memmove(slot + list->element_size, slot, (list->count - index) * list->element_size);
    memcpy(slot, value, list->element_size);
    ++list->count;
    meo_list_reindex_weak(list, index + 1);
    ++list->version;
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_list_add_stored(MeoEmbeddedList *list, const void *value) {
    return meo_list_insert_stored(list, list->count, value);
}

static void meo_list_set_stored(MeoEmbeddedList *list, size_t index, const void *value) {
#ifdef MEO_STRING_LIST_VIEW
    if (meo_string_list_source == list) meo_require_list(MEO_EMBED_ITERATING);
#endif
    void *slot = meo_list_stored_at(list, index);
    if (list->drop_element)
        list->drop_element(slot);
    memcpy(slot, value, list->element_size);
}

static MeoWeakControl *meo_list_read_weak(MeoEmbeddedList *list, size_t index) {
    MeoWeakEntry *entry = *(MeoWeakEntry **)meo_list_stored_at(list, index);
    return entry ? entry->block : NULL;
}

static int64_t meo_list_identity_index(MeoEmbeddedList *list, const MeoObject *needle, int reverse) {
    if (!list->element_size && !needle)
        return -1;
    for (size_t offset = 0; offset < list->count; ++offset) {
        size_t index = reverse ? list->count - 1 - offset : offset;
        MeoObject *candidate = list->element_size ? meo_weak_target(meo_list_read_weak(list, index)) :
                              list->items[index];
        if (candidate == needle)
            return (int64_t)index;
    }
    return -1;
}

/* On failure the caller still owns the staged weak handle. */
static MeoEmbedStatus meo_list_insert_weak(MeoEmbeddedList *list, size_t index, MeoWeakControl **owned) {
    if (meo_list_iterating(list))
        return MEO_EMBED_ITERATING;
    if (index > list->count)
        return MEO_EMBED_BOUNDS;
    int live = meo_weak_target(*owned) != NULL;
    if (!live)
        return MEO_EMBED_INVALID_WEAK;
    MeoWeakEntry *entry = live ? malloc(sizeof(*entry)) : NULL;
    if (live && !entry)
        return MEO_EMBED_NO_MEMORY;
    MeoEmbedStatus status = meo_list_insert_stored(list, index, &entry);
    if (status != MEO_EMBED_OK) {
        free(entry);
        return status;
    }
    meo_weak_entry_link(entry, owned, list, index, NULL);
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_list_add_weak(MeoEmbeddedList *list, MeoWeakControl **owned) {
    return meo_list_insert_weak(list, list->count, owned);
}

static MeoEmbedStatus meo_list_set_weak(MeoEmbeddedList *list, size_t index, MeoWeakControl **owned) {
    MeoWeakEntry **slot = meo_list_stored_at(list, index);
    if (!meo_weak_target(*owned))
        return MEO_EMBED_INVALID_WEAK;
    MeoWeakEntry *entry = malloc(sizeof(*entry));
    if (!entry)
        return MEO_EMBED_NO_MEMORY;
    meo_weak_entry_drop(slot);
    *slot = entry;
    meo_weak_entry_link(entry, owned, list, index, NULL);
    return MEO_EMBED_OK;
}

/* After the first match passes the mutation guard, compaction cannot fail. */
static size_t meo_list_compact_slot(MeoEmbeddedList *list, size_t index, size_t kept, int match) {
    size_t size = list->element_size;
    unsigned char *slot = list->storage + index * size;
    if (match) {
        if (index == kept) {
            if (meo_list_iterating(list))
                meo_require_list(MEO_EMBED_ITERATING);
            if (list->version == UINT64_MAX)
                meo_require_list(MEO_EMBED_LIMIT);
        }
        if (list->drop_element)
            list->drop_element(slot);
        return kept;
    }
    if (kept != index)
        memcpy(list->storage + kept * size, slot, size);
    return kept + 1;
}

static int64_t meo_list_finish_compaction(MeoEmbeddedList *list, size_t kept) {
    size_t removed = list->count - kept;
    if (removed) {
        memset(list->storage + kept * list->element_size, 0, removed * list->element_size);
        list->count = kept;
        meo_list_reindex_weak(list, 0);
        ++list->version;
    }
    return (int64_t)removed;
}

static int64_t meo_list_remove_weak_matches(MeoEmbeddedList *list, const MeoObject *needle) {
    size_t kept = 0;
    for (size_t index = 0; index < list->count; ++index) {
        int match = meo_weak_target(meo_list_read_weak(list, index)) == needle;
        kept = meo_list_compact_slot(list, index, kept, match);
    }
    return meo_list_finish_compaction(list, kept);
}

static int64_t meo_list_remove_expired(MeoEmbeddedList *list) {
    return meo_list_remove_weak_matches(list, NULL);
}

/* Weak result parameters receive one handle on success and stay unchanged on failure. */
static MeoEmbedStatus meo_list_observe(MeoEmbeddedList *list, size_t index, MeoWeakControl **result) {
    MeoWeakControl *weak;
    if (index >= list->count)
        return MEO_EMBED_BOUNDS;
    weak = meo_weak_acquire(list->items[index]);
    if (!weak)
        return MEO_EMBED_NO_MEMORY;
    *result = weak;
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_list_check_embedded_change(MeoEmbeddedList *list, size_t index, int replacing) {
    if (meo_list_iterating(list))
        return MEO_EMBED_ITERATING;
    if (index > list->count || (replacing && index == list->count))
        return MEO_EMBED_BOUNDS;
    if (list->version == UINT64_MAX || (!replacing && list->count == meo_list_max_capacity(list)))
        return MEO_EMBED_LIMIT;
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_list_insert_embedded_prepared(MeoEmbeddedList *list, size_t index,
                                                     MeoWeakControl **result, MeoObject *prepared) {
    size_t capacity = list->capacity;
    MeoObject **grown = NULL;
    MeoWeakControl *weak;
    MeoObject *child;
    if (prepared && result)
        abort();
    MeoEmbedStatus status = meo_list_check_embedded_change(list, index, 0);
    if (status != MEO_EMBED_OK)
        return status;
    if (list->count == capacity) {
        capacity = meo_list_growth_capacity(list);
        grown = meo_list_copy_buffer(list, capacity);
        if (!grown)
            return MEO_EMBED_NO_MEMORY;
    }
    child = prepared ? prepared : meo_stage_child(list->element_type, result ? &weak : NULL);
    if (!child) {
        free(grown);
        return MEO_EMBED_NO_MEMORY;
    }
    if (grown)
        meo_list_install_buffer(list, grown, capacity);
    meo_link_child(&list->header, child);
    if (index < list->count)
        memmove(list->items + index + 1, list->items + index,
                (list->count - index) * sizeof(*list->items));
    list->items[index] = child;
    ++list->count;
    ++list->version;
    if (result)
        *result = weak;
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_list_append_prepared(MeoEmbeddedList *list, MeoWeakControl **result, MeoObject *prepared) {
    return meo_list_insert_embedded_prepared(list, list->count, result, prepared);
}

static MeoEmbedStatus meo_list_append(MeoEmbeddedList *list, MeoWeakControl **result) {
    return meo_list_append_prepared(list, result, NULL);
}

static MeoEmbedStatus meo_list_replace_embedded_prepared(MeoEmbeddedList *list, size_t index,
                                                      MeoWeakControl **result, MeoObject *prepared) {
    MeoWeakControl *weak;
    MeoObject *child;
    if (prepared && result)
        abort();
    MeoEmbedStatus status = meo_list_check_embedded_change(list, index, 1);
    if (status != MEO_EMBED_OK)
        return status;
    child = prepared ? prepared : meo_stage_child(list->element_type, result ? &weak : NULL);
    if (!child)
        return MEO_EMBED_NO_MEMORY;
    meo_commit_child(&list->header, &list->items[index], child);
    ++list->version;
    if (result)
        *result = weak;
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_list_replace(MeoEmbeddedList *list, size_t index, MeoWeakControl **result) {
    return meo_list_replace_embedded_prepared(list, index, result, NULL);
}

static MeoEmbedStatus meo_list_remove(MeoEmbeddedList *list, size_t index) {
    MeoObject *child;
    if (meo_list_iterating(list))
        return MEO_EMBED_ITERATING;
    if (index >= list->count)
        return MEO_EMBED_BOUNDS;
    if (list->version == UINT64_MAX)
        return MEO_EMBED_LIMIT;
    if (list->element_size) {
        unsigned char *slot = list->storage + index * list->element_size;
        if (list->drop_element)
            list->drop_element(slot);
        --list->count;
        memmove(slot, slot + list->element_size, (list->count - index) * list->element_size);
        if (list->drop_element == meo_weak_entry_drop) {
            MeoWeakEntry **entries = (MeoWeakEntry **)list->storage;
            meo_list_reindex_weak(list, index);
            entries[list->count] = NULL;
        }
        ++list->version;
        return MEO_EMBED_OK;
    }
    child = list->items[index];
    --list->count;
    memmove(list->items + index, list->items + index + 1,
            (list->count - index) * sizeof(*list->items));
    list->items[list->count] = NULL;
    ++list->version;
    meo_destroy_subtree(child);
    return MEO_EMBED_OK;
}

static int64_t meo_list_remove_all_identity(MeoEmbeddedList *list, const MeoObject *needle) {
    if (list->element_size)
        return meo_list_remove_weak_matches(list, needle);
    int64_t index = meo_list_identity_index(list, needle, 0);
    if (index < 0)
        return 0;
    meo_require_list(meo_list_remove(list, (size_t)index));
    return 1;
}

static MeoEmbedStatus meo_list_clear(MeoEmbeddedList *list) {
    if (meo_list_iterating(list))
        return MEO_EMBED_ITERATING;
    if (list->count) {
        if (list->version == UINT64_MAX)
            return MEO_EMBED_LIMIT;
        if (!list->element_size) {
            MeoObject **items = list->items;
            size_t count = list->count;
            list->items = NULL;
            list->count = list->capacity = 0;
            ++list->version;
            for (size_t i = 0; i < count; ++i)
                meo_unlink(meo_allocation(items[i]));
            for (size_t i = 0; i < count; ++i)
                meo_invalidate_subtree(meo_allocation(items[i]));
            for (size_t i = 0; i < count; ++i)
                meo_reclaim_subtree(meo_allocation(items[i]));
            free(items);
            return MEO_EMBED_OK;
        }
        ++list->version;
    }
    meo_list_release_storage(list);
    return MEO_EMBED_OK;
}
