/* Internal identity edge cases which cannot escape a strong local in Meo yet. */
#include <assert.h>
#include <stdlib.h>
static int fail_calloc;
static void *view_probe_calloc(size_t count, size_t size) {
    if (fail_calloc) return NULL;
    return calloc(count, size);
}
#define calloc view_probe_calloc
#define main sample_main
#include "program.c"
#undef main
#undef calloc
#include "api.c"

static void empty_at_exit(void) {
    assert(!meo_owners);
    assert(!meo_active_runtime->debug_live_allocations);
    assert(!meo_active_runtime->debug_live_weak_controls);
}

static void release_nothing(void *pointer) { (void)pointer; }

int main(int argc, char **argv) {
    int mode = argc > 1 ? atoi(argv[1]) : 0;
    assert(!atexit(empty_at_exit));
    /* Test expiration that scoped source-level parameters cannot provoke. */
    if (!mode) {
        MeoOwner src, dst;
        unsigned char a = 1, b = 2;
        MeoNativeResource *r = meo_native_resource_new(&src, release_nothing);
        MeoNativeResource *old = meo_native_resource_new(&dst, release_nothing);
        meo_native_resource_acquire(r, &a);
        meo_native_resource_acquire(old, &b);
        MeoWeakControl *moved = meo_weak_from_owner((MeoObject *)r);
        MeoWeakControl *retired = meo_weak_from_owner((MeoObject *)old);
        uint64_t epoch = r->view_epoch, previous = old->view_epoch;
        meo_native_resource_move_local(&src, &dst);
        assert(meo_resource_target(moved, epoch) == (MeoNativeResource *)dst.object);
        assert(!meo_resource_target(retired, previous));
        uint64_t closed_epoch = old->view_epoch;
        assert(meo_resource_target(retired, closed_epoch) == old);
        meo_native_resource_acquire(old, &b);
        assert(!meo_resource_target(retired, closed_epoch));
        assert(!meo_resource_target(retired, previous));
        meo_native_resource_close(r);
        assert(!meo_resource_target(moved, epoch));
        meo_native_resource_acquire(r, &a);
        assert(!meo_resource_target(moved, epoch));
        epoch = r->view_epoch;
        meo_cleanup_to(NULL);
        assert(!meo_resource_target(moved, epoch));
        meo_weak_release(moved);
        meo_weak_release(retired);
    }
    MeoOwner b_owner, ownerValue, other_owner;
    MeoNativeBuffer *b = meo_native_buffer_new(&b_owner, 16);
    MeoNativeView *v = meo_native_view_new(&ownerValue, (MeoObject *)b, 0, 0, 0, 16);
    meo_native_view_set(v, 0, 17);
    unsigned char *bytes = b->bytes;
    fail_calloc = 1;
    assert(!meo_native_buffer_try_resize(b, 32));
    assert(meo_native_buffer_try_resize(b, 16));
    assert(b->bytes == bytes && b->length == 16 && !b->view_epoch);
    assert(meo_native_view_get(v, 0) == 17);
    fail_calloc = 0;
    MeoNativeView *other = meo_native_view_new(&other_owner, (MeoObject *)b, 0, 0, 0, 1);
    if (mode == 11 || mode == 12) {
        /* Locally consistent links need not form a rooted tree. */
        static const MeoTypeInfo kind = {sizeof(MeoObject)};
        MeoObject *a = meo_allocate_object(&kind);
        MeoObject *child = meo_allocate_object(&kind);
        assert(a && child);
        meo_link_child(a, child);
        if (mode == 11) meo_link_child(child, a);
        else meo_allocation(a)->links.first_child = NULL;
        meo_validate_runtime(1);
        abort();
    }
    if (mode >= 8 && mode <= 10) {
        /* Duplicate registrations must be diagnosed before either can free it. */
        MeoOwner first, second;
        MeoNativeResource *resource = meo_native_resource_new(&first, release_nothing);
        if (mode == 8) {
            meo_track_owner(&second, (MeoObject *)resource);
        } else if (mode == 9) {
            meo_track_static_owner(&second, (MeoObject *)resource);
        } else {
            meo_disarm_owner(&first);
            meo_track_static_owner(&first, (MeoObject *)resource);
            meo_track_static_owner(&second, (MeoObject *)resource);
        }
        meo_validate_runtime(1);
        abort();
    }
    if (mode == 1) {
        /* Destroy the backing while two views still hold its weak identity. */
        meo_disarm_owner_any(&b_owner);
        meo_destroy_subtree((MeoObject *)b);
        meo_native_view_get(v, 0);
    } else if (mode == 2) {
        /* The last representable epoch never wraps and cannot revive old views. */
        b->view_epoch = UINT64_MAX - 1;
        other->epoch = b->view_epoch;
        meo_native_buffer_resize(b, 32);
        meo_native_buffer_resize(b, 16);
        meo_native_view_get(other, 0);
    } else if (mode == 3) {
        b->view_epoch = UINT64_MAX;
        MeoOwner refused;
        meo_native_view_new(&refused, (MeoObject *)b, 0, 0, 0, 1);
    } else if (mode == 4) {
        /* Runtime defense in addition to the const-write compiler diagnostic. */
        v->readonly = 1;
        meo_native_view_set(v, 0, 7);
    } else if (mode >= 5) {
        MeoOwner r_owner, rv_owner;
        MeoNativeResource *r = meo_native_resource_new(&r_owner, release_nothing);
        unsigned char storage[8] = {0};
        r->handle = mode == 7 ? (void *)(UINTPTR_MAX - 2) : storage;
        /* A declared native range must not overflow the pointer address space. */
        MeoNativeView *rv = meo_native_view_new(&rv_owner, (MeoObject *)r, 1, 0, mode == 7 ? 4 : 0, 1);
        if (mode == 5) {
            meo_native_resource_close(r);
            r->handle = storage; /* deterministic same-address reacquisition */
        } else {
            meo_disarm_owner_any(&r_owner);
            meo_destroy_subtree((MeoObject *)r);
        }
        meo_native_view_get(rv, 0);
    }
    meo_cleanup_to(NULL);
    return 0;
}
