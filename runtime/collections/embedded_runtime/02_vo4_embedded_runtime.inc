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
    VO_EMBED_OK, VO_EMBED_BOUNDS, VO_EMBED_LIMIT, VO_EMBED_NO_MEMORY,
    VO_EMBED_ITERATING, VO_EMBED_MISSING, VO_EMBED_CONSTRUCTING, VO_EMBED_INVALID_WEAK
} VoEmbedStatus;

static void vo_require_embedded(VoEmbedStatus status) {
    if (status != VO_EMBED_OK) {
        vo_out_of_memory("VO4 embedded object allocation failed\n");
    }
}

/* Stage a fresh object and its optional weak result before publishing either. */
static VoObject *vo_stage_child(const VoTypeInfo *type, VoWeakControl **weak) {
    VoObject *child = vo_allocate_object(type);
    if (child && weak) {
        *weak = vo_weak_acquire(child);
        if (!*weak) {
            vo_destroy_subtree(child);
            return NULL;
        }
    }
    return child;
}

static void vo_commit_child(VoObject *parent, VoObject **slot, VoObject *child) {
    VoObject *old = *slot;
    vo_link_child(parent, child);
    *slot = child;
    if (old)
        vo_destroy_subtree(old);
}

static VoEmbedStatus vo_embedded_create(VoObject *parent, VoObject **slot,
                                       const VoTypeInfo *type) {
    VoObject *child = vo_stage_child(type, NULL);
    if (!child)
        return VO_EMBED_NO_MEMORY;
    vo_commit_child(parent, slot, child);
    return VO_EMBED_OK;
}

static void vo_embedded_clear(VoObject **slot) {
    VoObject *child = *slot;
    *slot = NULL;
    if (child)
        vo_destroy_subtree(child);
}

typedef struct VoNativeResource {
    VoObject header;
    void *handle;
    void (*release)(void *);
    int64_t (*release_status)(void *);
    uint64_t view_epoch;
    /* Only open sibling resources participate. No additional owner. */
    struct VoNativeResource *provider;
    size_t dependents;
#ifdef VO4_ASYNC_OPERATIONS
    VoRuntimeState *runtime;
    struct VoIoLifetime *lifetime;
#endif
} VoNativeResource;

#ifdef VO4_ASYNC_OPERATIONS
static int vo_io_defer_release(VoNativeResource *resource, void *handle);
static int vo_io_resource_busy(VoNativeResource *resource);
#endif
static void vo_native_resource_require_idle(VoObject *object) {
#ifdef VO4_ASYNC_OPERATIONS
    if (object && vo_io_resource_busy((VoNativeResource *)object)) {
        fputs("VO4 native resource has pending operations\n", stderr);
        vo_cleanup_and_exit();
    }
#else
    (void)object;
#endif
}

static void vo_native_resource_require_free(VoObject *object) {
    if (object && ((VoNativeResource *)object)->dependents) {
        fputs("VO4 native resource has live dependents\n", stderr);
        vo_cleanup_and_exit();
    }
}

static void vo_native_resource_require_provider(VoObject **provider, VoObject *moving) {
    vo_native_resource_require_idle(moving);
    if (!provider) return;
    vo_native_resource_require_idle(*provider);
    if (!*provider || !((VoNativeResource *)*provider)->handle || *provider == moving) {
        fputs("VO4 native resource dependency must remain open\n", stderr);
        vo_cleanup_and_exit();
    }
}

/* The provider is an earlier field on the same object. Publish the dependent
   first in sibling order so postorder cleanup always drops it first. */
static void vo_native_resource_attach(VoObject *object, VoObject **provider) {
    if (!provider) return;
    VoNativeResource *child = (VoNativeResource *)object;
    if (!child->handle) return;
    VoAllocation *node = vo_allocation(object);
    VoAllocation *parent = node->links.parent;
#ifdef VO4_RUNTIME_VALIDATE
    if (!parent || vo_allocation(*provider)->links.parent != parent ||
        child->provider || !((VoNativeResource *)*provider)->handle) abort();
#endif
    if (parent->links.first_child != node) {
        vo_unlink(node);
        vo_link_child(vo_payload(parent), object);
    }
    child->provider = (VoNativeResource *)*provider;
    ++child->provider->dependents;
}

/* A tracked, closed owner must exist before calling C. Registration of
   the result (including NULL) cannot allocate or run user code. */
static void vo_native_resource_acquire(VoNativeResource *resource, void *handle) {
    if (resource->handle) abort();
    /* A weak observation of an empty slot must not acquire access on refill. */
    if (handle && resource->header.weak_block && resource->view_epoch != UINT64_MAX)
        ++resource->view_epoch;
#ifdef VO4_ASYNC_OPERATIONS
    resource->runtime = vo_active_runtime;
#endif
    resource->handle = handle;
}
/* Close and native transfer invalidate views before any release callback.
   Saturation prevents identity reuse after arbitrary reacquisitions. */
static void *vo_native_resource_consumed(VoNativeResource *resource) {
    void *handle = resource->handle;
    if (handle) {
        vo_native_resource_require_free((VoObject *)resource);
        if (resource->provider) {
            --resource->provider->dependents;
            resource->provider = NULL;
        }
        resource->handle = NULL;
        if (resource->view_epoch != UINT64_MAX) ++resource->view_epoch;
#ifdef VO4_ASYNC_OPERATIONS
        if (resource->lifetime && vo_io_defer_release(resource, handle)) return NULL;
#endif
    }
    return handle;
}
/* All close paths consume once, before invoking the release binding. */
static VoMaybeInt64 vo_native_resource_finish(VoNativeResource *resource) {
    VoMaybeInt64 result = {0};
    void *handle = vo_native_resource_consumed(resource);
    if (!handle) return result;
    if (resource->release_status) {
        result.present = 1;
        result.value = resource->release_status(handle);
    } else resource->release(handle);
    return result;
}
static void vo_native_resource_close(VoNativeResource *resource) {
    (void)vo_native_resource_finish(resource);
}
static VoMaybeInt64 vo_native_resource_close_status(VoNativeResource *resource) {
    return vo_native_resource_finish(resource);
}

typedef struct {
    int posix;
#ifdef _WIN32
    DWORD windows;
#endif
} VoReleaseErrors;

static VoReleaseErrors vo_release_save(void) {
    VoReleaseErrors state;
#ifdef _WIN32
    state.windows = GetLastError();
#endif
    state.posix = errno;
    return state;
}
static void vo_release_restore(VoReleaseErrors state) {
    errno = state.posix;
#ifdef _WIN32
    SetLastError(state.windows);
#endif
}

/* Best effort without stdio allocation or a broken stderr pipe aborting cleanup. */
static void vo_release_write(const char *message, size_t length) {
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
static void vo_release_report(const char *label, int64_t code, const char *suffix,
                              const char *file, const char *directory, size_t length) {
    VoReleaseErrors saved = vo_release_save();
    char line[192], digits[20];
    size_t n = 0, count = 0;
    uint64_t magnitude = code < 0 ? 0 - (uint64_t)code : (uint64_t)code;
    while (*label && n < sizeof(line) - 24) line[n++] = *label++;
    if (code < 0) line[n++] = '-';
    do { digits[count++] = (char)('0' + magnitude % 10); magnitude /= 10; } while (magnitude);
    while (count) line[n++] = digits[--count];
    while (*suffix && n < sizeof(line) - 2) line[n++] = *suffix++;
    if (file) {
        vo_release_write(line, n);
        vo_release_write(file, strlen(file));
        if (directory) {
            static const char location[] = " in directory of ";
            vo_release_write(location, sizeof(location) - 1);
            vo_release_write(directory, length);
        }
        n = 0;
    }
#ifdef _WIN32
    line[n++] = '\r';
#endif
    line[n++] = '\n';
    vo_release_write(line, n);
    vo_release_restore(saved);
}
static void vo_release_code(const char *label, int64_t code) {
    vo_release_report(label, code, ")", NULL, NULL, 0);
}
static void vo_native_resource_release(VoObject *object) {
    static const char message[] = "VO4 native resource release failed\n";
    VoReleaseErrors saved = vo_release_save();
    VoMaybeInt64 status = vo_native_resource_finish((VoNativeResource *)object);
    if (status.present && status.value) vo_release_write(message, sizeof(message) - 1);
    vo_release_restore(saved);
}

static const VoTypeInfo vo_native_resource_type = {
    sizeof(VoNativeResource), vo_native_resource_release
};

static VoNativeResource *vo_native_resource_new_status(VoOwner *owner, void (*release)(void *), int64_t (*release_status)(void *)) {
    VoNativeResource *resource = vo_new_owner(owner, &vo_native_resource_type);
    resource->release = release;
    resource->release_status = release_status;
    return resource;
}

static VoNativeResource *vo_native_resource_new(VoOwner *owner, void (*release)(void *)) {
    return vo_native_resource_new_status(owner, release, NULL);
}

/* Validate the source before releasing an existing destination. Closing
   the old generation may defer release, but never moves a busy handle. */
static void *vo_native_resource_borrow(VoNativeResource *resource);
static void vo_native_resource_prepare_move(VoObject *source, VoOwner *destination) {
    VoNativeResource *from = (VoNativeResource *)source;
    VoNativeResource *to = (VoNativeResource *)destination->object;
    (void)vo_native_resource_borrow(from);
    vo_native_resource_require_idle(source);
    vo_native_resource_require_free(source);
#ifdef VO4_RUNTIME_VALIDATE
    if (!to || from == to || from->release != to->release || from->release_status != to->release_status)
        abort();
#endif
    if (to->handle) vo_native_resource_release(destination->object);
}

static void vo_native_resource_move_local(VoOwner *source, VoOwner *destination) {
    vo_native_resource_prepare_move(source->object, destination);
    VoObject *object = source->object;
    source->object = destination->object;
    destination->object = object;
}

/* Replace a field with the caller's registered empty root, preserving identity. */
static void vo_native_resource_take_field(VoObject *parent, VoObject **slot, VoOwner *destination) {
    vo_native_resource_prepare_move(*slot, destination);
    VoObject *moved = *slot;
    VoObject *empty = destination->object;
    vo_unlink(vo_allocation(moved));
    vo_link_child(parent, empty);
    *slot = empty;
    destination->object = moved;
}

static void vo_native_resource_prepare_field(VoObject *parent, VoObject **slot,
        void (*release)(void *), int64_t (*release_status)(void *)) {
    if (*slot) return;
    VoNativeResource *resource = (VoNativeResource *)vo_allocate_object(&vo_native_resource_type);
    if (!resource) { vo_out_of_memory("VO4 object allocation failed\n"); }
    resource->release = release;
    resource->release_status = release_status;
    vo_link_child(parent, (VoObject *)resource);
    *slot = (VoObject *)resource;
}

/* Publish only after staging succeeds. No fallible operation may separate
   disarming the temporary root from linking the new child. */
static void vo_native_resource_commit_field(VoObject *parent, VoObject **slot, VoOwner *staged, VoObject **provider) {
    vo_native_resource_require_free(*slot);
    vo_native_resource_require_provider(provider, staged->object);
    vo_disarm_owner(staged);
    vo_commit_child(parent, slot, staged->object);
    vo_native_resource_attach(*slot, provider);
}
/* Resolve each access against both weak liveness and the original handle generation. */
static VoNativeResource *vo_resource_target(VoWeakControl *weak, uint64_t epoch) {
    VoNativeResource *r = (VoNativeResource *)vo_weak_target(weak);
    return r && epoch != UINT64_MAX && r->view_epoch == epoch ? r : NULL;
}

static VoObject *vo_resource_parent(VoObject *parent) {
    if (!parent) {
        fputs("VO4 native resource receiver expired\n", stderr);
        vo_cleanup_and_exit();
    }
    return parent;
}
static void *vo_native_resource_borrow(VoNativeResource *resource) {
    if (!resource || !resource->handle) {
        fputs("VO4 native resource is closed\n", stderr);
        vo_cleanup_and_exit();
    }
#ifdef VO4_ASYNC_LIBRARY
    vo_native_resource_require_idle((VoObject *)resource);
#endif
    return resource->handle;
}

static void vo_native_resource_local_to_field(VoOwner *src, VoObject *parent, VoObject **slot, VoObject **provider) {
    vo_native_resource_require_free(*slot);
    vo_native_resource_require_provider(provider, src->object);
    VoNativeResource *resource = (VoNativeResource *)src->object;
    (void)vo_native_resource_borrow(resource);
    vo_native_resource_prepare_field(parent, slot, resource->release, resource->release_status);
    VoObject *retired = *slot;
    vo_native_resource_release(retired);
    vo_unlink(vo_allocation(retired));
    vo_link_child(parent, src->object);
    *slot = src->object;
    src->object = retired;
    vo_native_resource_attach(*slot, provider);
}

static void vo_native_resource_field_to_field(VoObject **src, VoObject *parent, VoObject **dst, VoObject **provider) {
    if (src == dst || (*src && *src == *dst)) {
        fputs("VO4 overlapping native resource move\n", stderr);
        vo_cleanup_and_exit();
    }
    vo_native_resource_require_free(*src);
    vo_native_resource_require_free(*dst);
    vo_native_resource_require_provider(provider, *src);
    VoObject *moved = *src;
    (void)vo_native_resource_borrow((VoNativeResource *)moved);
    vo_unlink(vo_allocation(moved));
    *src = NULL;
    vo_commit_child(parent, dst, moved);
    vo_native_resource_attach(moved, provider);
}

typedef struct VoNativeBuffer {
    VoObject header;
    unsigned char *bytes;
    size_t length;
    uint64_t view_epoch;
} VoNativeBuffer;

static void vo_native_buffer_release(VoObject *object) {
    free(((VoNativeBuffer *)object)->bytes);
}

static const VoTypeInfo vo_native_buffer_type = {
    sizeof(VoNativeBuffer), vo_native_buffer_release
};

static VoNativeBuffer *vo_native_buffer_new(VoOwner *owner, int64_t length) {
    if (length < 0 || (uint64_t)length > SIZE_MAX) {
        fputs("VO4 native buffer size out of range\n", stderr);
        vo_cleanup_and_exit();
    }
    VoNativeBuffer *buffer = vo_new_owner(owner, &vo_native_buffer_type);
    buffer->length = (size_t)length;
    buffer->bytes = calloc(buffer->length ? buffer->length : 1, 1);
    if (!buffer->bytes) {
        vo_out_of_memory("VO4 native buffer allocation failed\n");
    }
    return buffer;
}

static void vo_native_buffer_replace(VoNativeBuffer *buffer, unsigned char *bytes, size_t size) {
    if (buffer->view_epoch != UINT64_MAX) ++buffer->view_epoch;
    free(buffer->bytes);
    buffer->bytes = bytes;
    buffer->length = size;
}

/* Commit only after allocation succeeds; failure leaves all view identities intact. */
static int vo_native_buffer_try_resize(VoNativeBuffer *buffer, size_t size) {
    if (size == buffer->length) return 1;
    unsigned char *bytes = calloc(size ? size : 1, 1);
    if (!bytes) return 0;
    size_t preserved = size < buffer->length ? size : buffer->length;
    if (preserved) memcpy(bytes, buffer->bytes, preserved);
    vo_native_buffer_replace(buffer, bytes, size);
    return 1;
}

static void vo_native_buffer_resize(VoNativeBuffer *buffer, int64_t length) {
    if (length < 0 || (uint64_t)length > SIZE_MAX) {
        fputs("VO4 native buffer size out of range\n", stderr);
        vo_cleanup_and_exit();
    }
    if (!vo_native_buffer_try_resize(buffer, (size_t)length)) {
        vo_out_of_memory("VO4 native buffer allocation failed\n");
    }
}

static void vo_native_buffer_check(const VoNativeBuffer *buffer, int64_t index) {
    if (index < 0 || (uint64_t)index >= buffer->length) {
        fputs("VO4 native buffer index out of bounds\n", stderr);
        vo_cleanup_and_exit();
    }
}

static int64_t vo_native_buffer_get(const VoNativeBuffer *buffer, int64_t index) {
    vo_native_buffer_check(buffer, index);
    return buffer->bytes[(size_t)index];
}

static void vo_native_buffer_set(VoNativeBuffer *buffer, int64_t index, int64_t value) {
    vo_native_buffer_check(buffer, index);
    if ((uint64_t)value > UINT8_MAX) {
        fputs("VO4 native buffer byte out of range\n", stderr);
        vo_cleanup_and_exit();
    }
    buffer->bytes[(size_t)index] = (unsigned char)value;
}

/* Views retain only a weak control, never a storage address or owner slot. */
typedef struct VoNativeView {
    VoObject header;
    VoWeakControl *backing;
    uint64_t epoch;
    size_t offset, length;
    int resource, readonly;
} VoNativeView;

static void vo_native_view_failure(void) {
    fputs("VO4 native view invalid, read-only, or out of bounds\n", stderr);
    vo_cleanup_and_exit();
}
static void vo_native_view_release(VoObject *object) {
    vo_weak_release(((VoNativeView *)object)->backing);
}
#ifdef VO4_RUNTIME_VALIDATE
static void vo_native_view_visit(VoObject *object, VoWeakReferenceVisitor visit) {
    visit(((VoNativeView *)object)->backing);
}
#endif
static const VoTypeInfo vo_native_view_type = {
    sizeof(VoNativeView), vo_native_view_release, NULL
#ifdef VO4_RUNTIME_VALIDATE
    , vo_native_view_visit
#endif
};
static VoNativeView *vo_native_view_new(VoOwner *owner, VoObject *backing,
        int resource, int readonly, int64_t offset, int64_t count) {
    if (!backing || offset < 0 || count < 0 || (uint64_t)offset > SIZE_MAX ||
        (uint64_t)count > SIZE_MAX - (size_t)offset || count > INT64_MAX - offset)
        vo_native_view_failure();
    uint64_t epoch;
    if (resource) {
        VoNativeResource *r = (VoNativeResource *)backing;
        if (!r->handle || (uint64_t)offset > UINTPTR_MAX - (uintptr_t)r->handle ||
            (uint64_t)count > UINTPTR_MAX - (uintptr_t)r->handle - (size_t)offset)
            vo_native_view_failure();
        epoch = r->view_epoch;
    } else {
        VoNativeBuffer *b = (VoNativeBuffer *)backing;
        if (!b->bytes || (uint64_t)offset > b->length ||
            (uint64_t)count > b->length - (size_t)offset) vo_native_view_failure();
        epoch = b->view_epoch;
    }
    if (epoch == UINT64_MAX) vo_native_view_failure();
    VoNativeView *view = vo_new_owner(owner, &vo_native_view_type);
    view->backing = vo_weak_from_owner(backing);
    view->epoch = epoch; view->offset = (size_t)offset; view->length = (size_t)count;
    view->resource = resource; view->readonly = readonly;
    return view;
}
static unsigned char *vo_native_view_check(VoNativeView *view, int64_t index, int write) {
    VoObject *backing = vo_weak_target(view->backing);
    if (!backing || index < 0 || (uint64_t)index >= view->length || (write && view->readonly))
        vo_native_view_failure();
    unsigned char *bytes;
    if (view->resource) {
        VoNativeResource *r = (VoNativeResource *)backing;
        if (!r->handle || r->view_epoch != view->epoch) vo_native_view_failure();
        bytes = r->handle;
    } else {
        VoNativeBuffer *b = (VoNativeBuffer *)backing;
        if (!b->bytes || b->view_epoch != view->epoch || view->offset > b->length ||
            view->length > b->length - view->offset) vo_native_view_failure();
        bytes = b->bytes;
    }
    return bytes + view->offset + (size_t)index;
}
static int64_t vo_native_view_get(VoNativeView *view, int64_t index) {
    return *vo_native_view_check(view, index, 0);
}
static void vo_native_view_set(VoNativeView *view, int64_t index, int64_t value) {
    unsigned char *byte = vo_native_view_check(view, index, 1);
    if ((uint64_t)value > UINT8_MAX) vo_native_view_failure();
    *byte = (unsigned char)value;
}

/* The caller guarantees the native range is alive, accessible and not concurrently mutated. */
static void vo_native_pointer_copy_check(const void *pointer, const VoNativeBuffer *buffer,
        int64_t offset, int64_t native_offset, int64_t bound, int64_t count) {
    if (offset < 0 || native_offset < 0 || bound < 0 || count < 0 ||
        (uint64_t)bound > SIZE_MAX || (uint64_t)offset > buffer->length ||
        (uint64_t)count > buffer->length - (size_t)offset ||
        native_offset > bound || count > bound - native_offset || (!pointer && count)) {
        fputs("VO4 native pointer copy range out of bounds\n", stderr);
        vo_cleanup_and_exit();
    }
}

static void vo_native_pointer_copy_to_buffer(const void *pointer, VoNativeBuffer *buffer,
        int64_t offset, int64_t native_offset, int64_t bound, int64_t count) {
    vo_native_pointer_copy_check(pointer, buffer, offset, native_offset, bound, count);
    if (count) memmove(buffer->bytes + (size_t)offset,
                       (const unsigned char *)pointer + (size_t)native_offset, (size_t)count);
}

static void vo_native_pointer_copy_from_buffer(void *pointer, const VoNativeBuffer *buffer,
        int64_t offset, int64_t native_offset, int64_t bound, int64_t count) {
    vo_native_pointer_copy_check(pointer, buffer, offset, native_offset, bound, count);
    if (count) memmove((unsigned char *)pointer + (size_t)native_offset,
                       buffer->bytes + (size_t)offset, (size_t)count);
}

typedef struct VoEmbeddedList {
    VoObject header;
    const VoTypeInfo *element_type;
    VoObject **items;
    unsigned char *storage;
    size_t element_size;
    void (*drop_element)(void *);
    size_t count, capacity;
    size_t active_iterators;
    VoOwner *iterators;
    uint64_t version;
} VoEmbeddedList;

static void vo_require_list(VoEmbedStatus status) {
    if (status == VO_EMBED_NO_MEMORY) vo_out_of_memory("VO4 embedded list allocation failed\n");
    if (status == VO_EMBED_OK)
        return;
    fputs(status == VO_EMBED_BOUNDS ? "VO4 list index out of bounds\n" :
          status == VO_EMBED_ITERATING ? "VO4 cannot structurally modify a list during iteration\n" :
          status == VO_EMBED_INVALID_WEAK ? "VO4 cannot insert a null or expired weak reference\n" :
          status == VO_EMBED_LIMIT ? "VO4 list limit exceeded\n" :
          "VO4 embedded list allocation failed\n", stderr);
    vo_cleanup_and_exit();
}

static void vo_unlink_iterator(VoOwner *entry) {
    *entry->iterator_previous = entry->iterator_next;
    if (entry->iterator_next)
        entry->iterator_next->iterator_previous = entry->iterator_previous;
}

static void vo_link_iterator(VoOwner **head, VoOwner *entry, size_t *position) {
    entry->iterator_position = position;
    entry->iterator_next = *head;
    entry->iterator_previous = head;
    if (*head)
        (*head)->iterator_previous = &entry->iterator_next;
    *head = entry;
}

/* The hidden weak slot owns this registration. Destruction clears the
   weak target, so cleanup never follows links into a dead source. */
static void vo_end_source_iteration(VoObject *object, VoOwner *entry) {
    vo_unlink_iterator(entry);
    if (!object->weak_block->source_iterators)
        --vo_active_runtime->iterated_sources;
}
enum { VO_SOURCE_ACTIVE, VO_SOURCE_SNAPSHOT, VO_SOURCE_PAIRED, VO_SOURCE_INVALID };
static void vo_begin_source_iteration(VoOwner *entry, VoWeakControl **slot) {
    vo_track_weak(entry, slot);
    if (vo_weak_target(*slot)) {
        if (!(*slot)->source_iterators)
            ++vo_active_runtime->iterated_sources;
        vo_link_iterator(&(*slot)->source_iterators, entry, NULL);
        entry->end_observation = vo_end_source_iteration;
    }
}
static VoOwner *vo_source_iterators(VoObject *object) {
    return object && object->weak_block ? object->weak_block->source_iterators : NULL;
}
/* A structural change to owned storage affects every enclosing source.
   Follow ownership only. An unrelated weak observer has no such rights. */
static int vo_iterated_parent(VoObject *object, int expire, int paired_only) {
    if (!vo_active_runtime->iterated_sources || !object || !object->type) return 0;
    for (VoAllocation *p = vo_allocation(object)->links.parent; p; p = p->links.parent) {
        VoOwner *entry = vo_source_iterators(vo_payload(p));
        if (paired_only)
            while (entry && entry->source_state != VO_SOURCE_PAIRED) entry = entry->iterator_next;
        if (entry && !expire) return 1;
        /* Automatic weak removal must never fail or invoke user code.
           Existing cursors stop at the next boundary. New ones start fresh. */
        for (; entry; entry = entry->iterator_next)
            entry->source_state = VO_SOURCE_INVALID;
    }
    return 0;
}
typedef enum { VO_WRITE_FIELD, VO_WRITE_VALUE, VO_WRITE_STRUCTURAL } VoSourceWrite;
static void vo_check_source_write(VoObject *object, VoWeakControl *staged, VoSourceWrite kind) {
    VoOwner *guard = vo_source_iterators(object);
    if (kind == VO_WRITE_VALUE)
        while (guard && guard->source_state == VO_SOURCE_SNAPSHOT) guard = guard->iterator_next;
    if (guard || vo_iterated_parent(object, 0, kind != VO_WRITE_STRUCTURAL)) {
        vo_weak_release(staged);
        fputs("VO4 cannot modify an active iterable source\n", stderr);
        vo_cleanup_and_exit();
    }
}
static int vo_list_iterating(VoEmbeddedList *list) {
    return list->active_iterators || vo_iterated_parent(&list->header, 0, 0);
}
static void vo_list_swap_values(VoEmbeddedList *a, VoEmbeddedList *b) {
    if (vo_list_iterating(a) || vo_list_iterating(b)) vo_require_list(VO_EMBED_ITERATING);
    if (a == b) return;
    if (a->version == UINT64_MAX || b->version == UINT64_MAX) vo_require_list(VO_EMBED_LIMIT);
    unsigned char *data = a->storage;
    size_t count = a->count, capacity = a->capacity;
    a->storage = b->storage; a->count = b->count; a->capacity = b->capacity;
    b->storage = data; b->count = count; b->capacity = capacity;
    ++a->version; ++b->version;
}
static void vo_adjust_iterators(VoOwner *entry, size_t index) {
    for (; entry; entry = entry->iterator_next)
        if (*entry->iterator_position > index)
            --*entry->iterator_position;
}

static void vo_list_end_iteration(VoObject *object, VoOwner *entry) {
    --((VoEmbeddedList *)object)->active_iterators;
    vo_unlink_iterator(entry);
}

static void vo_list_begin_iteration(VoOwner *entry, VoWeakControl **slot, size_t *position) {
    VoEmbeddedList *list = (VoEmbeddedList *)vo_weak_target(*slot);
    vo_track_weak(entry, slot);
    if (list) {
        if (list->active_iterators == SIZE_MAX)
            vo_require_list(VO_EMBED_LIMIT);
        ++list->active_iterators;
        vo_link_iterator(&list->iterators, entry, position);
        entry->end_observation = vo_list_end_iteration;
    }
}

static size_t vo_list_index(int64_t index) {
    if (index < 0 || (uint64_t)index > SIZE_MAX)
        vo_require_list(VO_EMBED_BOUNDS);
    return (size_t)index;
}

/* Borrowed solely for immediate lowering to weak access or a counted handle. */
static VoObject *vo_list_at(VoEmbeddedList *list, int64_t index) {
    size_t position = vo_list_index(index);
    if (position >= list->count)
        vo_require_list(VO_EMBED_BOUNDS);
    return list->items[position];
}

static int64_t vo_list_count(const VoEmbeddedList *list) {
    if (list->count > INT64_MAX)
        vo_require_list(VO_EMBED_LIMIT);
    return (int64_t)list->count;
}

static size_t vo_list_element_size(const VoEmbeddedList *list) {
    return list->element_size ? list->element_size : sizeof(*list->items);
}

static size_t vo_list_max_capacity(const VoEmbeddedList *list) {
    size_t maximum = SIZE_MAX / vo_list_element_size(list);
    return maximum > INT64_MAX ? (size_t)INT64_MAX : maximum;
}

static size_t vo_list_growth_capacity(const VoEmbeddedList *list) {
    size_t maximum = vo_list_max_capacity(list);
    if (!list->capacity)
        return maximum < 4 ? maximum : 4;
    return list->capacity > maximum / 2 ? maximum : list->capacity * 2;
}

/* Copy only live slots. Ownership changes only when the new buffer is installed. */
static void *vo_list_copy_buffer(const VoEmbeddedList *list, size_t capacity) {
    size_t size = vo_list_element_size(list);
    void *grown = malloc(capacity * size);
    if (grown && list->count) {
        const void *old = list->element_size ? (const void *)list->storage : (const void *)list->items;
        memcpy(grown, old, list->count * size);
    }
    return grown;
}

static void vo_list_install_buffer(VoEmbeddedList *list, void *grown, size_t capacity) {
    if (list->element_size) {
        free(list->storage);
        list->storage = grown;
    } else {
        free(list->items);
        list->items = grown;
    }
    list->capacity = capacity;
}

static VoEmbedStatus vo_list_reserve(VoEmbeddedList *list, int64_t minimum) {
#ifdef VO4_STRING_LIST_VIEW
    if (vo_string_list_source == list) return VO_EMBED_ITERATING;
#endif
    if (minimum < 0 || (uint64_t)minimum > vo_list_max_capacity(list))
        return VO_EMBED_LIMIT;
    size_t capacity = (size_t)minimum;
    if (capacity <= list->capacity)
        return VO_EMBED_OK;
    void *grown = vo_list_copy_buffer(list, capacity);
    if (!grown)
        return VO_EMBED_NO_MEMORY;
    vo_list_install_buffer(list, grown, capacity);
    return VO_EMBED_OK;
}

static void vo_list_release_storage(VoEmbeddedList *list) {
    if (list->drop_element)
        for (size_t i = 0; i < list->count; ++i)
            list->drop_element(list->storage + i * list->element_size);
    free(list->storage);
    free(list->items);
    list->storage = NULL;
    list->items = NULL;
    list->count = list->capacity = 0;
}

static void vo_list_release_fields(VoObject *header) {
    vo_list_release_storage((VoEmbeddedList *)header);
}

static const VoTypeInfo vo_embedded_list_type = {
    sizeof(VoEmbeddedList), vo_list_release_fields
};

static VoEmbeddedList *vo_list_new_owner(VoOwner *owner, const VoTypeInfo *element_type) {
    VoEmbeddedList *list = vo_new_owner(owner, &vo_embedded_list_type);
    list->element_type = element_type;
    return list;
}

static VoEmbedStatus vo_list_create_field(VoObject *parent, VoObject **slot,
                                         const VoTypeInfo *element_type) {
    VoEmbeddedList *list = (VoEmbeddedList *)vo_allocate_object(&vo_embedded_list_type);
    if (!list)
        return VO_EMBED_NO_MEMORY;
    list->element_type = element_type;
    vo_commit_child(parent, slot, &list->header);
    return VO_EMBED_OK;
}

/* A list slot moves with its buffer. Map entries are independently allocated. */
struct VoWeakEntry {
    VoWeakControl *block;
    VoEmbeddedList *list;
    size_t index;
    VoWeakEntry **map_slot;
    void *collection;
    void *map_entry;
    void (*expire)(VoWeakEntry *);
    VoWeakEntry *next, **previous_link;
    #ifdef VO4_RUNTIME_VALIDATE
    VoWeakEntry *debug_previous, *debug_next;
    #endif
};

#ifdef VO4_RUNTIME_VALIDATE
static int vo_debug_has_weak_entry(const VoWeakEntry *candidate) {
    size_t steps = 0;
    for (VoWeakEntry *entry = vo_debug_weak_entries; entry; entry = entry->debug_next) {
        if (entry == candidate)
            return 1;
        if (++steps > vo_debug_live_weak_entries)
            return 0;
    }
    return 0;
}
static void vo_debug_register_weak_entry(VoWeakEntry *entry) {
    entry->debug_previous = NULL;
    entry->debug_next = vo_debug_weak_entries;
    if (vo_debug_weak_entries)
        vo_debug_weak_entries->debug_previous = entry;
    vo_debug_weak_entries = entry;
    ++vo_debug_live_weak_entries;
}
static void vo_debug_unregister_weak_entry(VoWeakEntry *entry) {
    if (entry->debug_previous)
        entry->debug_previous->debug_next = entry->debug_next;
    else if (vo_debug_weak_entries == entry)
        vo_debug_weak_entries = entry->debug_next;
    else
        vo_debug_fail("weak collection entry missing from registry");
    if (entry->debug_next)
        entry->debug_next->debug_previous = entry->debug_previous;
    if (!vo_debug_live_weak_entries)
        vo_debug_fail("weak collection entry count underflow");
    --vo_debug_live_weak_entries;
}
#endif

static void vo_weak_entries_invalidate(VoWeakControl *block) {
    while (block->collection_entries) {
        VoWeakEntry *entry = block->collection_entries;
        block->collection_entries = entry->next;
        if (entry->next)
            entry->next->previous_link = &block->collection_entries;
        #ifdef VO4_RUNTIME_VALIDATE
        vo_debug_unregister_weak_entry(entry);
        block->debug_invalidating = 1;
        #endif
        if (entry->expire) {
            entry->expire(entry);
        } else {
            VoEmbeddedList *list = entry->list;
            size_t index = entry->index;
            VoWeakEntry **items = (VoWeakEntry **)list->storage;
            vo_iterated_parent(&list->header, 1, 0);
            vo_adjust_iterators(list->iterators, index);
            --list->count;
            memmove(items + index, items + index + 1, (list->count - index) * sizeof(*items));
            items[list->count] = NULL;
            for (size_t i = index; i < list->count; ++i)
                if (items[i]) items[i]->index = i;
        }
        #ifdef VO4_RUNTIME_VALIDATE
        block->debug_invalidating = 0;
        #endif
        free(entry);
        /* This entry keeps the block alive while its callback unlinks other entries. */
        int last = block->collection_entries == NULL;
        vo_weak_release(block);
        if (last) return;
    }
}

static void vo_weak_entry_drop(void *slot) {
    VoWeakEntry *entry = *(VoWeakEntry **)slot;
    if (!entry)
        return;
    *entry->previous_link = entry->next;
    if (entry->next)
        entry->next->previous_link = entry->previous_link;
    #ifdef VO4_RUNTIME_VALIDATE
    vo_debug_unregister_weak_entry(entry);
    #endif
    vo_weak_release(entry->block);
    free(entry);
}

static void vo_weak_entry_link(VoWeakEntry *entry, VoWeakControl **owned,
                               VoEmbeddedList *list, size_t index, VoWeakEntry **map_slot) {
    if (entry) {
        VoWeakControl *block = *owned;
        *entry = (VoWeakEntry){.block = block, .list = list, .index = index, .map_slot = map_slot,
                               .next = block->collection_entries, .previous_link = &block->collection_entries};
        if (entry->next)
            entry->next->previous_link = &entry->next;
        block->collection_entries = entry;
        #ifdef VO4_RUNTIME_VALIDATE
        vo_debug_register_weak_entry(entry);
        #endif
    } else {
        vo_weak_release(*owned);
    }
    *owned = NULL;
}

#ifdef VO4_RUNTIME_VALIDATE
static void vo_debug_check_owner(VoOwner *owner, int stable_state) {
    if (owner->object) {
        vo_debug_require(vo_debug_has_object(owner->object),
                         "owner points to a non-live object");
        if (stable_state) {
            VoAllocation *node = vo_allocation(owner->object);
            vo_debug_require(!node->links.parent, "strong owner is not an ownership root");
            vo_debug_require(!node->links.debug_owned, "object has multiple strong owners");
            node->links.debug_owned = 1;
        }
    }
    if (owner->weak_slot && *owner->weak_slot)
        vo_debug_require(vo_debug_has_weak_control(*owner->weak_slot),
                         "owner points to an unregistered weak control block");
    if (stable_state && owner->weak_slot)
        vo_debug_count_weak_reference(*owner->weak_slot);
    if (stable_state && owner->visit_value)
        owner->visit_value(owner->value_slot, vo_debug_count_weak_reference);
}

static void vo_validate_runtime(int stable_state) {
    size_t allocation_count = 0;
    VoAllocation *previous_allocation = NULL;
    if (stable_state) {
        vo_debug_require(!vo_invalidating_subtree, "subtree invalidation at stable state");
        vo_debug_require(!vo_pending_expirations, "pending expiration at stable state");
        size_t reset_count = 0;
        for (VoWeakControl *block = vo_debug_weak_controls; block; block = block->debug_next) {
            if (++reset_count > vo_debug_live_weak_controls)
                vo_debug_fail("weak control registry contains a cycle");
            block->debug_reference_count = 0;
        }
        vo_debug_require(reset_count == vo_debug_live_weak_controls,
                         "live weak control block count is inconsistent");
    }
    for (VoAllocation *node = vo_debug_allocations; node; node = node->links.debug_next) {
        if (++allocation_count > vo_debug_live_allocations)
            vo_debug_fail("object allocation registry contains a cycle");
        vo_debug_require(node->links.debug_previous == previous_allocation,
                         "object allocation registry links are inconsistent");
        VoObject *object = vo_payload(node);
        if (stable_state)
            vo_debug_require(!node->links.pending, "pending object at stable state");
        vo_debug_require(object->type && object->type->size >= sizeof(*object),
                         "live object has invalid type metadata");
        if (stable_state) {
            node->links.debug_owned = 0;
            vo_visit_collection_values(object, vo_debug_count_weak_reference);
            for (const VoTypeInfo *type = object->type; type; type = type->base_type)
                if (type->visit_weak_references)
                    type->visit_weak_references(object, vo_debug_count_weak_reference);
        }
        if (!node->links.parent)
            vo_debug_require(!node->links.previous && !node->links.next,
                             "ownership root has sibling links");
        size_t children = 0;
        VoAllocation *previous_child = NULL;
        for (VoAllocation *child = node->links.first_child; child; child = child->links.next) {
            vo_debug_require(vo_debug_has_allocation(child),
                             "owned child is not live");
            if (++children > vo_debug_live_allocations)
                vo_debug_fail("ownership child list contains a cycle");
            vo_debug_require(child->links.parent == node &&
                             child->links.previous == previous_child,
                             "parent/child ownership links are inconsistent");
            previous_child = child;
        }
        if (object->weak_block) {
            vo_debug_require(vo_debug_has_weak_control(object->weak_block),
                             "object points to an unregistered weak control block");
            vo_debug_require(object->weak_block->object == object,
                             "object and weak control block disagree");
        }
        previous_allocation = node;
    }
    vo_debug_require(allocation_count == vo_debug_live_allocations,
                     "live object allocation count is inconsistent");
    /* Child chains and their back-links are now checked. A walk from
       every root visits each reachable allocation once. A detached cycle
       or a missing child link leaves the total short. No stack or heap. */
    size_t reached = 0;
    for (VoAllocation *root = vo_debug_allocations; root; root = root->links.debug_next) {
        if (root->links.parent) continue;
        VoAllocation *node = root;
        while (node) {
            vo_debug_require(++reached <= allocation_count, "ownership traversal repeated a node");
            if (node->links.first_child) {
                node = node->links.first_child;
                continue;
            }
            while (node && !node->links.next) node = node->links.parent;
            if (node) node = node->links.next;
        }
    }
    vo_debug_require(reached == allocation_count, "object unreachable from ownership roots");
    VoDebugOwnerStack active_stack = {vo_owners, vo_debug_suspended_owner_stacks};
    VoDebugOwnerStack *slow_stack = active_stack.next, *fast_stack = active_stack.next;
    while (fast_stack && fast_stack->next) {
        slow_stack = slow_stack->next;
        fast_stack = fast_stack->next->next;
        vo_debug_require(slow_stack != fast_stack, "suspended owner stack registry contains a cycle");
    }
    for (VoDebugOwnerStack *stack = &active_stack; stack; stack = stack->next) {
        VoOwner *slow = stack->owners, *fast = stack->owners;
        while (fast && fast->previous) {
            slow = slow->previous;
            fast = fast->previous->previous;
            vo_debug_require(slow != fast, "cleanup owner stack contains a cycle");
        }
    }
    for (VoDebugOwnerStack *stack = &active_stack; stack; stack = stack->next) {
        for (VoOwner *owner = stack->owners; owner; owner = owner->previous) {
            for (VoDebugOwnerStack *other_stack = stack->next; other_stack; other_stack = other_stack->next)
                for (VoOwner *other = other_stack->owners; other; other = other->previous)
                    vo_debug_require(owner != other, "cleanup owner occurs on multiple stacks");
            vo_debug_check_owner(owner, stable_state);
        }
    }
    VoOwner *slow_static = vo_static_owners, *fast_static = vo_static_owners;
    while (fast_static && fast_static->static_next) {
        slow_static = slow_static->static_next;
        fast_static = fast_static->static_next->static_next;
        vo_debug_require(slow_static != fast_static, "static owner registry contains a cycle");
    }
    for (VoOwner *owner = vo_static_owners; owner; owner = owner->static_next) {
        for (VoDebugOwnerStack *stack = &active_stack; stack; stack = stack->next)
            for (VoOwner *other = stack->owners; other; other = other->previous)
                vo_debug_require(other != owner, "cleanup owner also occurs in static registry");
        vo_debug_check_owner(owner, stable_state);
    }
    size_t weak_control_count = 0, linked_entry_count = 0, iterated_sources = 0;
    VoWeakControl *previous_control = NULL;
    for (VoWeakControl *block = vo_debug_weak_controls; block; block = block->debug_next) {
        if (++weak_control_count > vo_debug_live_weak_controls)
            vo_debug_fail("weak control registry contains a cycle");
        vo_debug_require(block->debug_previous == previous_control && block->weak_count,
                         "weak control registry or reference count is invalid");
        vo_debug_require(!block->debug_invalidating || (!stable_state && !block->object),
                         "weak control invalidation state is inconsistent");
        if (block->object) {
            vo_debug_require(vo_debug_has_object(block->object),
                             "weak control block points to a non-live object");
            vo_debug_require(block->object->weak_block == block,
                             "weak control block and object disagree");
        } else {
            vo_debug_require(!block->collection_entries || block->debug_invalidating,
                             "expired weak control block retains collection entries");
        }
        if (block->source_iterators) ++iterated_sources;
        VoOwner **link = &block->source_iterators;
        size_t observers = 0;
        for (VoOwner *guard = *link; guard; guard = guard->iterator_next) {
            vo_debug_require(block->object && ++observers <= block->weak_count &&
                             guard->iterator_previous == link && guard->weak_slot &&
                             *guard->weak_slot == block && guard->end_observation == vo_end_source_iteration,
                             "invalid iterable source registration");
            link = &guard->iterator_next;
        }
        size_t entries_for_block = 0;
        VoWeakEntry **expected_previous_link = &block->collection_entries;
        for (VoWeakEntry *entry = block->collection_entries; entry; entry = entry->next) {
            vo_debug_require(vo_debug_has_weak_entry(entry),
                             "weak control block links an unregistered collection entry");
            if (++entries_for_block > block->weak_count)
                vo_debug_fail("weak collection entries exceed the weak reference count");
            vo_debug_require(entry->block == block && entry->previous_link == expected_previous_link &&
                             *expected_previous_link == entry,
                             "weak collection entry links are inconsistent");
            if (stable_state)
                vo_debug_count_weak_reference(block);
            if (entry->next) {
                vo_debug_require(vo_debug_has_weak_entry(entry->next),
                                 "next weak collection entry is not registered");
                vo_debug_require(entry->next->previous_link == &entry->next,
                                 "weak collection entry backlink is inconsistent");
            }
            if (entry->map_slot) {
                vo_debug_require(!entry->list && *entry->map_slot == entry,
                                 "weak map entry slot is inconsistent");
            } else {
                vo_debug_require(entry->list && vo_debug_has_object(&entry->list->header),
                                 "weak list entry points to a non-live list");
                vo_debug_require(entry->list->element_size == sizeof(VoWeakEntry *) &&
                                 entry->list->drop_element == vo_weak_entry_drop &&
                                 entry->index < entry->list->count && entry->list->storage,
                                 "weak list entry has invalid storage metadata");
                vo_debug_require(((VoWeakEntry **)entry->list->storage)[entry->index] == entry,
                                 "weak list slot does not point back to its entry");
            }
            ++linked_entry_count;
            expected_previous_link = &entry->next;
        }
        vo_debug_require(entries_for_block <= block->weak_count,
                         "weak reference count is smaller than its collection entry count");
        if (stable_state)
            vo_debug_require(block->debug_reference_count == block->weak_count,
                             "weak reference count does not match live weak handles");
        previous_control = block;
    }
    vo_debug_require(weak_control_count == vo_debug_live_weak_controls,
                     "live weak control block count is inconsistent");
    vo_debug_require(iterated_sources == vo_active_runtime->iterated_sources,
                     "iterable source count is inconsistent");
    size_t weak_entry_count = 0;
    VoWeakEntry *previous_entry = NULL;
    for (VoWeakEntry *entry = vo_debug_weak_entries; entry; entry = entry->debug_next) {
        if (++weak_entry_count > vo_debug_live_weak_entries)
            vo_debug_fail("weak collection entry registry contains a cycle");
        vo_debug_require(entry->debug_previous == previous_entry &&
                         vo_debug_has_weak_control(entry->block),
                         "weak collection entry registry is inconsistent");
        previous_entry = entry;
    }
    vo_debug_require(weak_entry_count == vo_debug_live_weak_entries &&
                     linked_entry_count == weak_entry_count,
                     "weak collection entry counts are inconsistent");
}
#endif

static void vo_list_drop_text(void *slot) {
    vo_string_release(slot);
}

static void vo_list_drop_maybe_text(void *slot) {
    vo_string_release(&((VoMaybeString *)slot)->value);
}

static void vo_list_configure_storage(VoEmbeddedList *list, size_t size, void (*drop)(void *)) {
    list->element_size = size;
    list->drop_element = drop;
}

static VoEmbeddedList *vo_list_new_stored(VoOwner *owner, size_t size, void (*drop)(void *)) {
    VoEmbeddedList *list = vo_list_new_owner(owner, NULL);
    vo_list_configure_storage(list, size, drop);
    return list;
}

static VoEmbedStatus vo_list_create_stored(VoObject *parent, VoObject **slot,
                                          size_t size, void (*drop)(void *)) {
    VoEmbedStatus status = vo_list_create_field(parent, slot, NULL);
    if (status == VO_EMBED_OK)
        vo_list_configure_storage((VoEmbeddedList *)*slot, size, drop);
    return status;
}

static void *vo_list_stored_at(VoEmbeddedList *list, size_t index) {
    if (index >= list->count)
        vo_require_list(VO_EMBED_BOUNDS);
    return list->storage + index * list->element_size;
}

static void vo_list_reindex_weak(VoEmbeddedList *list, size_t start) {
    if (list->drop_element != vo_weak_entry_drop)
        return;
    VoWeakEntry **entries = (VoWeakEntry **)list->storage;
    for (size_t i = start; i < list->count; ++i)
        if (entries[i])
            entries[i]->index = i;
}

static VoEmbedStatus vo_list_insert_stored(VoEmbeddedList *list, size_t index, const void *value) {
    if (vo_list_iterating(list))
        return VO_EMBED_ITERATING;
    if (index > list->count)
        return VO_EMBED_BOUNDS;
    if (list->count == vo_list_max_capacity(list) || list->version == UINT64_MAX)
        return VO_EMBED_LIMIT;
    if (list->count == list->capacity) {
        VoEmbedStatus status = vo_list_reserve(list, (int64_t)vo_list_growth_capacity(list));
        if (status != VO_EMBED_OK)
            return status;
    }
    unsigned char *slot = list->storage + index * list->element_size;
    if (index < list->count)
        memmove(slot + list->element_size, slot, (list->count - index) * list->element_size);
    memcpy(slot, value, list->element_size);
    ++list->count;
    vo_list_reindex_weak(list, index + 1);
    ++list->version;
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_list_add_stored(VoEmbeddedList *list, const void *value) {
    return vo_list_insert_stored(list, list->count, value);
}

static void vo_list_set_stored(VoEmbeddedList *list, size_t index, const void *value) {
#ifdef VO4_STRING_LIST_VIEW
    if (vo_string_list_source == list) vo_require_list(VO_EMBED_ITERATING);
#endif
    void *slot = vo_list_stored_at(list, index);
    if (list->drop_element)
        list->drop_element(slot);
    memcpy(slot, value, list->element_size);
}

static VoWeakControl *vo_list_read_weak(VoEmbeddedList *list, size_t index) {
    VoWeakEntry *entry = *(VoWeakEntry **)vo_list_stored_at(list, index);
    return entry ? entry->block : NULL;
}

static int64_t vo_list_identity_index(VoEmbeddedList *list, const VoObject *needle, int reverse) {
    if (!list->element_size && !needle)
        return -1;
    for (size_t offset = 0; offset < list->count; ++offset) {
        size_t index = reverse ? list->count - 1 - offset : offset;
        VoObject *candidate = list->element_size ? vo_weak_target(vo_list_read_weak(list, index)) :
                              list->items[index];
        if (candidate == needle)
            return (int64_t)index;
    }
    return -1;
}

/* On failure the caller still owns the staged weak handle. */
static VoEmbedStatus vo_list_insert_weak(VoEmbeddedList *list, size_t index, VoWeakControl **owned) {
    if (vo_list_iterating(list))
        return VO_EMBED_ITERATING;
    if (index > list->count)
        return VO_EMBED_BOUNDS;
    int live = vo_weak_target(*owned) != NULL;
    if (!live)
        return VO_EMBED_INVALID_WEAK;
    VoWeakEntry *entry = live ? malloc(sizeof(*entry)) : NULL;
    if (live && !entry)
        return VO_EMBED_NO_MEMORY;
    VoEmbedStatus status = vo_list_insert_stored(list, index, &entry);
    if (status != VO_EMBED_OK) {
        free(entry);
        return status;
    }
    vo_weak_entry_link(entry, owned, list, index, NULL);
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_list_add_weak(VoEmbeddedList *list, VoWeakControl **owned) {
    return vo_list_insert_weak(list, list->count, owned);
}

static VoEmbedStatus vo_list_set_weak(VoEmbeddedList *list, size_t index, VoWeakControl **owned) {
    VoWeakEntry **slot = vo_list_stored_at(list, index);
    int live = vo_weak_target(*owned) != NULL;
    if (!live) {
        if (vo_list_iterating(list))
            return VO_EMBED_ITERATING;
        if (list->version == UINT64_MAX)
            return VO_EMBED_LIMIT;
        vo_weak_entry_drop(slot);
        --list->count;
        memmove(slot, slot + 1, (list->count - index) * sizeof(*slot));
        ((VoWeakEntry **)list->storage)[list->count] = NULL;
        vo_list_reindex_weak(list, index);
        ++list->version;
        vo_weak_release(*owned);
        *owned = NULL;
        return VO_EMBED_OK;
    }
    VoWeakEntry *entry = live ? malloc(sizeof(*entry)) : NULL;
    if (live && !entry)
        return VO_EMBED_NO_MEMORY;
    vo_weak_entry_drop(slot);
    *slot = entry;
    vo_weak_entry_link(entry, owned, list, index, NULL);
    return VO_EMBED_OK;
}

/* After the first match passes the mutation guard, compaction cannot fail. */
static size_t vo_list_compact_slot(VoEmbeddedList *list, size_t index, size_t kept, int match) {
    size_t size = list->element_size;
    unsigned char *slot = list->storage + index * size;
    if (match) {
        if (index == kept) {
            if (vo_list_iterating(list))
                vo_require_list(VO_EMBED_ITERATING);
            if (list->version == UINT64_MAX)
                vo_require_list(VO_EMBED_LIMIT);
        }
        if (list->drop_element)
            list->drop_element(slot);
        return kept;
    }
    if (kept != index)
        memcpy(list->storage + kept * size, slot, size);
    return kept + 1;
}

static int64_t vo_list_finish_compaction(VoEmbeddedList *list, size_t kept) {
    size_t removed = list->count - kept;
    if (removed) {
        memset(list->storage + kept * list->element_size, 0, removed * list->element_size);
        list->count = kept;
        vo_list_reindex_weak(list, 0);
        ++list->version;
    }
    return (int64_t)removed;
}

static int64_t vo_list_remove_weak_matches(VoEmbeddedList *list, const VoObject *needle) {
    size_t kept = 0;
    for (size_t index = 0; index < list->count; ++index) {
        int match = vo_weak_target(vo_list_read_weak(list, index)) == needle;
        kept = vo_list_compact_slot(list, index, kept, match);
    }
    return vo_list_finish_compaction(list, kept);
}

static int64_t vo_list_remove_expired(VoEmbeddedList *list) {
    return vo_list_remove_weak_matches(list, NULL);
}

/* Weak result parameters receive one handle on success and stay unchanged on failure. */
static VoEmbedStatus vo_list_observe(VoEmbeddedList *list, size_t index, VoWeakControl **result) {
    VoWeakControl *weak;
    if (index >= list->count)
        return VO_EMBED_BOUNDS;
    weak = vo_weak_acquire(list->items[index]);
    if (!weak)
        return VO_EMBED_NO_MEMORY;
    *result = weak;
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_list_check_embedded_change(VoEmbeddedList *list, size_t index, int replacing) {
    if (vo_list_iterating(list))
        return VO_EMBED_ITERATING;
    if (index > list->count || (replacing && index == list->count))
        return VO_EMBED_BOUNDS;
    if (list->version == UINT64_MAX || (!replacing && list->count == vo_list_max_capacity(list)))
        return VO_EMBED_LIMIT;
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_list_insert_embedded_prepared(VoEmbeddedList *list, size_t index,
                                                     VoWeakControl **result, VoObject *prepared) {
    size_t capacity = list->capacity;
    VoObject **grown = NULL;
    VoWeakControl *weak;
    VoObject *child;
    if (prepared && result)
        abort();
    VoEmbedStatus status = vo_list_check_embedded_change(list, index, 0);
    if (status != VO_EMBED_OK)
        return status;
    if (list->count == capacity) {
        capacity = vo_list_growth_capacity(list);
        grown = vo_list_copy_buffer(list, capacity);
        if (!grown)
            return VO_EMBED_NO_MEMORY;
    }
    child = prepared ? prepared : vo_stage_child(list->element_type, result ? &weak : NULL);
    if (!child) {
        free(grown);
        return VO_EMBED_NO_MEMORY;
    }
    if (grown)
        vo_list_install_buffer(list, grown, capacity);
    vo_link_child(&list->header, child);
    if (index < list->count)
        memmove(list->items + index + 1, list->items + index,
                (list->count - index) * sizeof(*list->items));
    list->items[index] = child;
    ++list->count;
    ++list->version;
    if (result)
        *result = weak;
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_list_append_prepared(VoEmbeddedList *list, VoWeakControl **result, VoObject *prepared) {
    return vo_list_insert_embedded_prepared(list, list->count, result, prepared);
}

static VoEmbedStatus vo_list_append(VoEmbeddedList *list, VoWeakControl **result) {
    return vo_list_append_prepared(list, result, NULL);
}

static VoEmbedStatus vo_list_replace_embedded_prepared(VoEmbeddedList *list, size_t index,
                                                      VoWeakControl **result, VoObject *prepared) {
    VoWeakControl *weak;
    VoObject *child;
    if (prepared && result)
        abort();
    VoEmbedStatus status = vo_list_check_embedded_change(list, index, 1);
    if (status != VO_EMBED_OK)
        return status;
    child = prepared ? prepared : vo_stage_child(list->element_type, result ? &weak : NULL);
    if (!child)
        return VO_EMBED_NO_MEMORY;
    vo_commit_child(&list->header, &list->items[index], child);
    ++list->version;
    if (result)
        *result = weak;
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_list_replace(VoEmbeddedList *list, size_t index, VoWeakControl **result) {
    return vo_list_replace_embedded_prepared(list, index, result, NULL);
}

static VoEmbedStatus vo_list_remove(VoEmbeddedList *list, size_t index) {
    VoObject *child;
    if (vo_list_iterating(list))
        return VO_EMBED_ITERATING;
    if (index >= list->count)
        return VO_EMBED_BOUNDS;
    if (list->version == UINT64_MAX)
        return VO_EMBED_LIMIT;
    if (list->element_size) {
        unsigned char *slot = list->storage + index * list->element_size;
        if (list->drop_element)
            list->drop_element(slot);
        --list->count;
        memmove(slot, slot + list->element_size, (list->count - index) * list->element_size);
        if (list->drop_element == vo_weak_entry_drop) {
            VoWeakEntry **entries = (VoWeakEntry **)list->storage;
            vo_list_reindex_weak(list, index);
            entries[list->count] = NULL;
        }
        ++list->version;
        return VO_EMBED_OK;
    }
    child = list->items[index];
    --list->count;
    memmove(list->items + index, list->items + index + 1,
            (list->count - index) * sizeof(*list->items));
    list->items[list->count] = NULL;
    ++list->version;
    vo_destroy_subtree(child);
    return VO_EMBED_OK;
}

static int64_t vo_list_remove_all_identity(VoEmbeddedList *list, const VoObject *needle) {
    if (list->element_size)
        return vo_list_remove_weak_matches(list, needle);
    int64_t index = vo_list_identity_index(list, needle, 0);
    if (index < 0)
        return 0;
    vo_require_list(vo_list_remove(list, (size_t)index));
    return 1;
}

static VoEmbedStatus vo_list_clear(VoEmbeddedList *list) {
    if (vo_list_iterating(list))
        return VO_EMBED_ITERATING;
    if (list->count) {
        if (list->version == UINT64_MAX)
            return VO_EMBED_LIMIT;
        if (!list->element_size) {
            VoObject **items = list->items;
            size_t count = list->count;
            list->items = NULL;
            list->count = list->capacity = 0;
            ++list->version;
            for (size_t i = 0; i < count; ++i)
                vo_unlink(vo_allocation(items[i]));
            for (size_t i = 0; i < count; ++i)
                vo_invalidate_subtree(vo_allocation(items[i]));
            for (size_t i = 0; i < count; ++i)
                vo_reclaim_subtree(vo_allocation(items[i]));
            free(items);
            return VO_EMBED_OK;
        }
        ++list->version;
    }
    vo_list_release_storage(list);
    return VO_EMBED_OK;
}

