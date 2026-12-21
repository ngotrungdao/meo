/* Internal identity edge cases which cannot escape a strong local in Vo4 yet. */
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
    assert(!vo_owners);
    assert(!vo_active_runtime->debug_live_allocations);
    assert(!vo_active_runtime->debug_live_weak_controls);
}

static void release_nothing(void *pointer) { (void)pointer; }

int main(int argc, char **argv) {
    int mode = argc > 1 ? atoi(argv[1]) : 0;
    assert(!atexit(empty_at_exit));
    /* Test expiration that scoped source-level parameters cannot provoke. */
    if (!mode) {
        VoOwner src, dst;
        unsigned char a = 1, b = 2;
        VoNativeResource *r = vo_native_resource_new(&src, release_nothing);
        VoNativeResource *old = vo_native_resource_new(&dst, release_nothing);
        vo_native_resource_acquire(r, &a);
        vo_native_resource_acquire(old, &b);
        VoWeakControl *moved = vo_weak_from_owner((VoObject *)r);
        VoWeakControl *retired = vo_weak_from_owner((VoObject *)old);
        uint64_t epoch = r->view_epoch, previous = old->view_epoch;
        vo_native_resource_move_local(&src, &dst);
        assert(vo_resource_target(moved, epoch) == (VoNativeResource *)dst.object);
        assert(!vo_resource_target(retired, previous));
        uint64_t closed_epoch = old->view_epoch;
        assert(vo_resource_target(retired, closed_epoch) == old);
        vo_native_resource_acquire(old, &b);
        assert(!vo_resource_target(retired, closed_epoch));
        assert(!vo_resource_target(retired, previous));
        vo_native_resource_close(r);
        assert(!vo_resource_target(moved, epoch));
        vo_native_resource_acquire(r, &a);
        assert(!vo_resource_target(moved, epoch));
        epoch = r->view_epoch;
        vo_cleanup_to(NULL);
        assert(!vo_resource_target(moved, epoch));
        vo_weak_release(moved);
        vo_weak_release(retired);
    }
    VoOwner b_owner, v_owner, other_owner;
    VoNativeBuffer *b = vo_native_buffer_new(&b_owner, 16);
    VoNativeView *v = vo_native_view_new(&v_owner, (VoObject *)b, 0, 0, 0, 16);
    vo_native_view_set(v, 0, 17);
    unsigned char *bytes = b->bytes;
    fail_calloc = 1;
    assert(!vo_native_buffer_try_resize(b, 32));
    assert(vo_native_buffer_try_resize(b, 16));
    assert(b->bytes == bytes && b->length == 16 && !b->view_epoch);
    assert(vo_native_view_get(v, 0) == 17);
    fail_calloc = 0;
    VoNativeView *other = vo_native_view_new(&other_owner, (VoObject *)b, 0, 0, 0, 1);
    if (mode == 11 || mode == 12) {
        /* Locally consistent links need not form a rooted tree. */
        static const VoTypeInfo kind = {sizeof(VoObject)};
        VoObject *a = vo_allocate_object(&kind);
        VoObject *child = vo_allocate_object(&kind);
        assert(a && child);
        vo_link_child(a, child);
        if (mode == 11) vo_link_child(child, a);
        else vo_allocation(a)->links.first_child = NULL;
        vo_validate_runtime(1);
        abort();
    }
    if (mode >= 8 && mode <= 10) {
        /* Duplicate registrations must be diagnosed before either can free it. */
        VoOwner first, second;
        VoNativeResource *resource = vo_native_resource_new(&first, release_nothing);
        if (mode == 8) {
            vo_track_owner(&second, (VoObject *)resource);
        } else if (mode == 9) {
            vo_track_static_owner(&second, (VoObject *)resource);
        } else {
            vo_disarm_owner(&first);
            vo_track_static_owner(&first, (VoObject *)resource);
            vo_track_static_owner(&second, (VoObject *)resource);
        }
        vo_validate_runtime(1);
        abort();
    }
    if (mode == 1) {
        /* Destroy the backing while two views still hold its weak identity. */
        vo_disarm_owner_any(&b_owner);
        vo_destroy_subtree((VoObject *)b);
        vo_native_view_get(v, 0);
    } else if (mode == 2) {
        /* The last representable epoch never wraps and cannot revive old views. */
        b->view_epoch = UINT64_MAX - 1;
        other->epoch = b->view_epoch;
        vo_native_buffer_resize(b, 32);
        vo_native_buffer_resize(b, 16);
        vo_native_view_get(other, 0);
    } else if (mode == 3) {
        b->view_epoch = UINT64_MAX;
        VoOwner refused;
        vo_native_view_new(&refused, (VoObject *)b, 0, 0, 0, 1);
    } else if (mode == 4) {
        /* Runtime defense in addition to the const-write compiler diagnostic. */
        v->readonly = 1;
        vo_native_view_set(v, 0, 7);
    } else if (mode >= 5) {
        VoOwner r_owner, rv_owner;
        VoNativeResource *r = vo_native_resource_new(&r_owner, release_nothing);
        unsigned char storage[8] = {0};
        r->handle = mode == 7 ? (void *)(UINTPTR_MAX - 2) : storage;
        /* A declared native range must not overflow the pointer address space. */
        VoNativeView *rv = vo_native_view_new(&rv_owner, (VoObject *)r, 1, 0, mode == 7 ? 4 : 0, 1);
        if (mode == 5) {
            vo_native_resource_close(r);
            r->handle = storage; /* deterministic same-address reacquisition */
        } else {
            vo_disarm_owner_any(&r_owner);
            vo_destroy_subtree((VoObject *)r);
        }
        vo_native_view_get(rv, 0);
    }
    vo_cleanup_to(NULL);
    return 0;
}
