#undef main
#define main vo_unused_generated_main
#include "runtime.c"
#undef main

#define VO_PROPAGATION_EMBEDDED
#include "coroutine_propagation_probe.c"

int64_t vo_probe_task_id(void);
void vo_probe_suspend(void);

typedef struct StackNote {
    VoObject object;
    int id;
} StackNote;

static unsigned stack_destroyed[2];
static PropContext *stack_contexts[2];
#ifdef VO_PROBE_COORDINATED_FATAL
static int stack_fatal;
static unsigned stack_created[2], stack_finally[2], stack_inner_entered[2], stack_inner_finally[2];
static unsigned stack_catch_resumed[2], stack_outer_caught[2];

static void mark_stack_fatal(void) {
    stack_fatal = 1;
    fatal_cleanup_started = 1;
}
#endif

#ifdef VO_PROBE_FATAL_FINALIZER_ACTIONS
static unsigned finalizer_objects, finalizer_object_failures;
static unsigned finalizer_exceptions, finalizer_exception_failures, finalizer_released;

static void release_finalizer_object(VoObject *object) {
    (void)object;
    ++finalizer_released;
}

static const VoTypeInfo finalizer_type = {
    .size = sizeof(VoObject), .release_fields = release_finalizer_object
};

static void run_fatal_finalizers(PropContext *context, int id) {
    VoExceptionRecord *primary = context->pending;
    void *primary_payload = primary ? primary->payload : NULL;
    int64_t primary_code = primary_payload ? caught_code(context) : 0;
    VoOwner *boundary = vo_owners;
    VoOwner object_owner;
    VoObject *object = vo_allocate_object(&finalizer_type);
    if (object) {
        ++finalizer_objects;
        vo_track_owner(&object_owner, object);
#ifdef VO_PROBE_BREAK_FINALIZER_RESOURCE
        if (id == 0)
            vo_disarm_owner(&object_owner);
        else
#endif
            vo_cleanup_to(boundary);
    } else {
        ++finalizer_object_failures;
    }

    PropContext secondary = {0};
    VoOwner secondary_owner;
    vo_exception_track(&secondary_owner, &secondary.pending);
    PropStatus status = raise_failure(&secondary, id + 200);
    if (status == PROP_EXCEPTION) {
        require(caught_code(&secondary) == id + 200, "finalizer exception changed");
        ++finalizer_exceptions;
    } else {
        require(status == PROP_FATAL, "unexpected finalizer status");
        ++finalizer_exception_failures;
    }
    vo_cleanup_to(boundary);
    require(context->pending == primary &&
            (!primary || primary->payload == primary_payload) &&
            (!primary_payload || caught_code(context) == primary_code),
            "finalizer changed the pending primary exception");
}
#endif

static void release_stack_note(VoObject *object) {
    StackNote *note = (StackNote *)object;
    require(note->id == 0 || note->id == 1, "invalid stack note");
    ++stack_destroyed[note->id];
}

static const VoTypeInfo stack_note_type = {
    .size = sizeof(StackNote), .release_fields = release_stack_note
};

static PropStatus suspend_then_raise(PropContext *context, int id) {
    printf("%d try\n", id);
    vo_probe_suspend();
    require(vo_probe_task_id() == id, "nested call resumed as another task");
#ifdef VO_PROBE_COORDINATED_FATAL
    if (stack_fatal)
        return PROP_FATAL;
#endif
    PropStatus status = raise_failure(context, id + 100);
#ifdef VO_PROBE_COORDINATED_FATAL
    if (status == PROP_FATAL)
        mark_stack_fatal();
#endif
    return status;
}

static PropStatus suspend_in_catch(PropContext *context, int id) {
#ifdef VO_PROBE_COORDINATED_FATAL
    ++stack_inner_entered[id];
#endif
    PropStatus status = suspend_then_raise(context, id);
    if (status == PROP_EXCEPTION) {
        require(caught_code(context) == id + 100, "inner catch has wrong exception");
        VoExceptionRecord *caught = context->pending;
        printf("%lld catch\n", (long long)caught_code(context));
        vo_probe_suspend();
#ifdef VO_PROBE_BREAK_PROPAGATION
        *(int64_t *)context->pending->payload = -1;
#endif
        require(vo_probe_task_id() == id && context->pending == caught &&
                caught_code(context) == id + 100, "catch state changed across suspension");
#ifdef VO_PROBE_COORDINATED_FATAL
        if (stack_fatal)
            status = PROP_FATAL;
        else
            ++stack_catch_resumed[id];
#endif
    }
#ifdef VO_PROBE_COORDINATED_FATAL
    ++stack_inner_finally[id];
#endif
    return status;
}

int vo_generated_program_main(void) {
    int id = (int)vo_probe_task_id();
    require((id == 0 || id == 1) && !stack_contexts[id], "invalid task identity");
    VoOwner *boundary = vo_owners;
    PropContext context = {0};
    VoOwner pending_owner, weak_owner, object_owner;
    VoWeakControl *observed = NULL;
    stack_contexts[id] = &context;
    vo_exception_track(&pending_owner, &context.pending);
    vo_track_weak(&weak_owner, &observed);
#ifdef VO_PROBE_COORDINATED_FATAL
    PropStatus status = PROP_FATAL;
    StackNote *note = (StackNote *)vo_allocate_object(&stack_note_type);
    if (!note) {
        mark_stack_fatal();
        goto finally;
    }
    vo_track_owner(&object_owner, &note->object);
    ++stack_created[id];
#else
    StackNote *note = vo_new_owner(&object_owner, &stack_note_type);
#endif
    note->id = id;
#ifdef VO_PROBE_COORDINATED_FATAL
    observed = vo_weak_acquire(&note->object);
    if (!observed) {
        mark_stack_fatal();
        goto finally;
    }
    status = suspend_in_catch(&context, id);
    if (status == PROP_FATAL)
        goto finally;
#else
    observed = vo_weak_from_owner(&note->object);
    PropStatus status = suspend_in_catch(&context, id);
#endif
    require(status == PROP_EXCEPTION && caught_code(&context) == id + 100,
            "rethrow reached wrong outer catch");
#ifdef VO_PROBE_COORDINATED_FATAL
    ++stack_outer_caught[id];
#endif
    printf("%d finally\n", id);
#ifdef VO_PROBE_COORDINATED_FATAL
finally:
#ifndef VO_PROBE_BREAK_FATAL_FINALLY
    ++stack_finally[id];
#else
    if (id != 0)
        ++stack_finally[id];
#endif
#ifdef VO_PROBE_BREAK_FATAL_ALLOC
    if (stack_fatal)
        (void)malloc(1);
#endif
#ifdef VO_PROBE_FATAL_FINALIZER_ACTIONS
    if (stack_fatal)
        run_fatal_finalizers(&context, id);
#endif
#endif
    vo_cleanup_to(&weak_owner);
    require(!vo_weak_target(observed) &&
#ifdef VO_PROBE_COORDINATED_FATAL
            stack_destroyed[id] == stack_created[id],
#else
            stack_destroyed[id] == 1,
#endif
            "stack task ownership cleanup failed");
#ifdef VO_PROBE_COORDINATED_FATAL
    if (!stack_fatal)
#endif
    printf("%d expired\n", id);
#ifdef VO_PROBE_BREAK_FATAL_EXCEPTION
    if (stack_fatal && context.pending)
        context.pending = NULL;
    else
#endif
    vo_exception_record_drop(&context.pending);
    stack_contexts[id] = NULL;
    check_and_cleanup(boundary);
    require(!context.pending, "stack task retained an exception");
    return 0;
}
