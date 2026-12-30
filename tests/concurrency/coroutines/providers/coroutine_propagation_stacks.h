#undef main
#define main meo_unused_generated_main
#include "runtime.c"
#undef main

#define MEO_PROPAGATION_EMBEDDED
#include "coroutine_propagation_probe.c"

int64_t meo_probe_task_id(void);
void meo_probe_suspend(void);

typedef struct StackNote {
    MeoObject object;
    int id;
} StackNote;

static unsigned stack_destroyed[2];
static PropContext *stack_contexts[2];
#ifdef MEO_PROBE_COORDINATED_FATAL
static int stack_fatal;
static unsigned stack_created[2], stack_finally[2], stack_inner_entered[2], stack_inner_finally[2];
static unsigned stack_catch_resumed[2], stack_outer_caught[2];

static void mark_stack_fatal(void) {
    stack_fatal = 1;
    fatal_cleanup_started = 1;
}
#endif

#ifdef MEO_PROBE_FATAL_FINALIZER_ACTIONS
static unsigned finalizer_objects, finalizer_object_failures;
static unsigned finalizer_exceptions, finalizer_exception_failures, finalizer_released;

static void release_finalizer_object(MeoObject *object) {
    (void)object;
    ++finalizer_released;
}

static const MeoTypeInfo finalizer_type = {
    .size = sizeof(MeoObject), .release_fields = release_finalizer_object
};

static void run_fatal_finalizers(PropContext *context, int id) {
    MeoExceptionRecord *primary = context->pending;
    void *primary_payload = primary ? primary->payload : NULL;
    int64_t primary_code = primary_payload ? caught_code(context) : 0;
    MeoOwner *boundary = meo_owners;
    MeoOwner object_owner;
    MeoObject *object = meo_allocate_object(&finalizer_type);
    if (object) {
        ++finalizer_objects;
        meo_track_owner(&object_owner, object);
#ifdef MEO_PROBE_BREAK_FINALIZER_RESOURCE
        if (id == 0)
            meo_disarm_owner(&object_owner);
        else
#endif
            meo_cleanup_to(boundary);
    } else {
        ++finalizer_object_failures;
    }

    PropContext secondary = {0};
    MeoOwner secondary_owner;
    meo_exception_track(&secondary_owner, &secondary.pending);
    PropStatus status = raise_failure(&secondary, id + 200);
    if (status == PROP_EXCEPTION) {
        require(caught_code(&secondary) == id + 200, "finalizer exception changed");
        ++finalizer_exceptions;
    } else {
        require(status == PROP_FATAL, "unexpected finalizer status");
        ++finalizer_exception_failures;
    }
    meo_cleanup_to(boundary);
    require(context->pending == primary &&
            (!primary || primary->payload == primary_payload) &&
            (!primary_payload || caught_code(context) == primary_code),
            "finalizer changed the pending primary exception");
}
#endif

static void release_stack_note(MeoObject *object) {
    StackNote *note = (StackNote *)object;
    require(note->id == 0 || note->id == 1, "invalid stack note");
    ++stack_destroyed[note->id];
}

static const MeoTypeInfo stack_note_type = {
    .size = sizeof(StackNote), .release_fields = release_stack_note
};

static PropStatus suspend_then_raise(PropContext *context, int id) {
    printf("%d try\n", id);
    meo_probe_suspend();
    require(meo_probe_task_id() == id, "nested call resumed as another task");
#ifdef MEO_PROBE_COORDINATED_FATAL
    if (stack_fatal)
        return PROP_FATAL;
#endif
    PropStatus status = raise_failure(context, id + 100);
#ifdef MEO_PROBE_COORDINATED_FATAL
    if (status == PROP_FATAL)
        mark_stack_fatal();
#endif
    return status;
}

static PropStatus suspend_in_catch(PropContext *context, int id) {
#ifdef MEO_PROBE_COORDINATED_FATAL
    ++stack_inner_entered[id];
#endif
    PropStatus status = suspend_then_raise(context, id);
    if (status == PROP_EXCEPTION) {
        require(caught_code(context) == id + 100, "inner catch has wrong exception");
        MeoExceptionRecord *caught = context->pending;
        printf("%lld catch\n", (long long)caught_code(context));
        meo_probe_suspend();
#ifdef MEO_PROBE_BREAK_PROPAGATION
        *(int64_t *)context->pending->payload = -1;
#endif
        require(meo_probe_task_id() == id && context->pending == caught &&
                caught_code(context) == id + 100, "catch state changed across suspension");
#ifdef MEO_PROBE_COORDINATED_FATAL
        if (stack_fatal)
            status = PROP_FATAL;
        else
            ++stack_catch_resumed[id];
#endif
    }
#ifdef MEO_PROBE_COORDINATED_FATAL
    ++stack_inner_finally[id];
#endif
    return status;
}

int meo_generated_program_main(void) {
    int id = (int)meo_probe_task_id();
    require((id == 0 || id == 1) && !stack_contexts[id], "invalid task identity");
    MeoOwner *boundary = meo_owners;
    PropContext context = {0};
    MeoOwner pending_owner, weak_owner, object_owner;
    MeoWeakControl *observed = NULL;
    stack_contexts[id] = &context;
    meo_exception_track(&pending_owner, &context.pending);
    meo_track_weak(&weak_owner, &observed);
#ifdef MEO_PROBE_COORDINATED_FATAL
    PropStatus status = PROP_FATAL;
    StackNote *note = (StackNote *)meo_allocate_object(&stack_note_type);
    if (!note) {
        mark_stack_fatal();
        goto finally;
    }
    meo_track_owner(&object_owner, &note->object);
    ++stack_created[id];
#else
    StackNote *note = meo_new_owner(&object_owner, &stack_note_type);
#endif
    note->id = id;
#ifdef MEO_PROBE_COORDINATED_FATAL
    observed = meo_weak_acquire(&note->object);
    if (!observed) {
        mark_stack_fatal();
        goto finally;
    }
    status = suspend_in_catch(&context, id);
    if (status == PROP_FATAL)
        goto finally;
#else
    observed = meo_weak_from_owner(&note->object);
    PropStatus status = suspend_in_catch(&context, id);
#endif
    require(status == PROP_EXCEPTION && caught_code(&context) == id + 100,
            "rethrow reached wrong outer catch");
#ifdef MEO_PROBE_COORDINATED_FATAL
    ++stack_outer_caught[id];
#endif
    printf("%d finally\n", id);
#ifdef MEO_PROBE_COORDINATED_FATAL
finally:
#ifndef MEO_PROBE_BREAK_FATAL_FINALLY
    ++stack_finally[id];
#else
    if (id != 0)
        ++stack_finally[id];
#endif
#ifdef MEO_PROBE_BREAK_FATAL_ALLOC
    if (stack_fatal)
        (void)malloc(1);
#endif
#ifdef MEO_PROBE_FATAL_FINALIZER_ACTIONS
    if (stack_fatal)
        run_fatal_finalizers(&context, id);
#endif
#endif
    meo_cleanup_to(&weak_owner);
    require(!meo_weak_target(observed) &&
#ifdef MEO_PROBE_COORDINATED_FATAL
            stack_destroyed[id] == stack_created[id],
#else
            stack_destroyed[id] == 1,
#endif
            "stack task ownership cleanup failed");
#ifdef MEO_PROBE_COORDINATED_FATAL
    if (!stack_fatal)
#endif
    printf("%d expired\n", id);
#ifdef MEO_PROBE_BREAK_FATAL_EXCEPTION
    if (stack_fatal && context.pending)
        context.pending = NULL;
    else
#endif
    meo_exception_record_drop(&context.pending);
    stack_contexts[id] = NULL;
    check_and_cleanup(boundary);
    require(!context.pending, "stack task retained an exception");
    return 0;
}
