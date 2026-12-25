static int generated_fatal;
static int generated_failure_part;
#ifdef MEO_PROBE_AUTO_TASKS
static unsigned generated_events[2][5];
static unsigned generated_checks[2][4];
static unsigned generated_native_opened[2], generated_native_closed[2];
static void *generated_native_handle[2];
static int generated_secondary;
#else
static unsigned generated_events[2][4];
static unsigned generated_checks[2][2];
#endif
static unsigned generated_results[2];
static int64_t generated_status[2];
static MeoExceptionRecord *generated_caught[2];
static void *generated_payload[2];

void meo_probe_save_catch(void) {
    MeoExceptionRecord *record = meo_catch_context ? meo_catch_context->record : NULL;
    if (!record || !record->payload || generated_caught[current_task])
        abort();
    int64_t code;
    memcpy(&code, record->payload, sizeof(code));
    if (code != current_task + 100)
        abort();
    generated_caught[current_task] = record;
    generated_payload[current_task] = record->payload;
}

int64_t meo_probe_task_check(int64_t stage) {
#ifdef MEO_PROBE_AUTO_TASKS
    const int max_stage = 3;
#else
    const int max_stage = 1;
#endif
    if (stage < 0 || stage > max_stage || ++generated_checks[current_task][stage] != 1)
        abort();
    if (stage == 1) {
        MeoExceptionRecord *record = meo_catch_context ? meo_catch_context->record : NULL;
        if (!record || record != generated_caught[current_task] ||
                record->payload != generated_payload[current_task]) {
            fputs("generated task catch identity changed\n", stderr);
            abort();
        }
        int64_t code;
        memcpy(&code, record->payload, sizeof(code));
        if (code != current_task + 100)
            abort();
    }
#ifdef MEO_PROBE_AUTO_TASKS
    MeoExceptionRecord **primary_slot = NULL;
    MeoExceptionRecord *primary = NULL;
    void *primary_payload = NULL;
    int64_t primary_code = 0;
    if (stage == 3 && !generated_fatal) {
        for (MeoOwner *owner = meo_owners; owner; owner = owner->previous) {
            if (owner->drop_value == meo_exception_record_drop) {
                MeoExceptionRecord *candidate = *(MeoExceptionRecord **)owner->value_slot;
                if (candidate && candidate->name && strcmp(candidate->name, "Failure") == 0) {
                    primary_slot = owner->value_slot;
                    primary = candidate;
                    break;
                }
            }
        }
        if (!primary || !primary->payload)
            abort();
        primary_payload = primary->payload;
        memcpy(&primary_code, primary_payload, sizeof(primary_code));
        if (primary_code != current_task + 100)
            abort();
    }
#endif
    if (generated_fatal)
        return 91;
    int part = generated_failure_part;
#ifdef MEO_PROBE_AUTO_TASKS
    int inject = current_task == 1 && ((stage == 0 && part >= 1 && part <= 2) ||
                                       (stage == 2 && part >= 3 && part <= 4) ||
                                       (stage == 3 && part >= 5 && part <= 6));
    if (part > 4)
        part -= 4;
    else if (part > 2)
        part -= 2;
#else
    int inject = stage == 0 && current_task == 1 && part;
#endif
    MeoExceptionRecord *record = inject && part == 1 ?
        NULL : tracked_calloc(1, sizeof(*record));
    int failed = record == NULL;
    if (record) {
        record->payload = inject && part == 2 ?
            NULL : tracked_malloc(sizeof(int64_t));
        failed = record->payload == NULL;
#ifdef MEO_PROBE_BREAK_GENERATED_PARTIAL
        if (!(inject && part == 2))
#endif
            meo_exception_record_drop(&record);
    }
#ifdef MEO_PROBE_AUTO_TASKS
    if (primary_slot && (*primary_slot != primary || primary->payload != primary_payload ||
                         memcmp(primary_payload, &primary_code, sizeof(primary_code)) != 0)) {
        fputs("generated task pending exception changed during cleanup\n", stderr);
        abort();
    }
#endif
    if (failed) {
        generated_fatal = 1;
        return 91;
    }
    if (generated_actual_fatal && stage == 0 && current_task == 1) {
        if (tasks[0].completed || tasks[0].yields != 2 || !tasks[0].state.caught ||
                tasks[1].yields != 1 || tasks[1].completed)
            abort();
        fail_allocation = allocation_attempts + 1;
        generated_fatal_record_size = meo_throw_storage_size();
        generated_fatal_armed = 1;
        fprintf(stderr, "generated fatal armed: task=1 next=%u peer=0 yields=2 caught=1\n",
                fail_allocation);
    }
    return 0;
}

#ifdef MEO_PROBE_AUTO_TASKS
int64_t meo_probe_task_secondary(void) {
    return generated_secondary && !generated_fatal;
}

int64_t meo_probe_fatal_secondary(void) {
    return generated_secondary && generated_fatal;
}

void *meo_probe_native_open(void) {
    void *handle = tracked_malloc(1);
    if (!handle || generated_native_handle[current_task] || ++generated_native_opened[current_task] != 1)
        abort();
    generated_native_handle[current_task] = handle;
    return handle;
}

void meo_probe_native_close(void *handle) {
    if (!handle || handle != generated_native_handle[current_task])
        abort();
#ifdef MEO_PROBE_BREAK_GENERATED_NATIVE_COUNT
    if (current_task != 0)
#endif
        ++generated_native_closed[current_task];
    if (generated_native_closed[current_task] > 1)
        abort();
    generated_native_handle[current_task] = NULL;
#ifdef MEO_PROBE_BREAK_GENERATED_NATIVE
    if (current_task == 0)
        return;
#endif
    tracked_free(handle);
}
#endif

void meo_probe_task_event(int64_t event) {
#ifdef MEO_PROBE_AUTO_TASKS
    const int max_event = 5;
#else
    const int max_event = 4;
#endif
    if (event < 1 || event > max_event)
        abort();
#ifdef MEO_PROBE_AUTO_TASKS
    if (event == 5) {
        MeoExceptionRecord *record = meo_catch_context ? meo_catch_context->record : NULL;
        int64_t code;
        if (!record || !record->payload || strcmp(record->name, "Failure") != 0)
            abort();
        memcpy(&code, record->payload, sizeof(code));
        if (code != current_task + 300)
            abort();
    }
#endif
#ifdef MEO_PROBE_BREAK_GENERATED_FINALLY
    if (current_task == 0 && event == 1)
        return;
#endif
    ++generated_events[current_task][event - 1];
}

void meo_probe_task_result(int64_t status) {
    if ((status != 0 && status != 91) || ++generated_results[current_task] != 1)
        abort();
    generated_status[current_task] = status;
}

static int generated_task_results_valid(void) {
    for (int i = 0; i < 2; ++i) {
#ifdef MEO_PROBE_AUTO_TASKS
        int body_failure = generated_failure_part == 1 || generated_failure_part == 2 ||
                           generated_failure_part == 5 || generated_failure_part == 6;
        int expected_catch = !body_failure || i == 0;
        int expected_normal = !generated_failure_part ||
                              ((generated_failure_part == 3 || generated_failure_part == 4) && i == 1);
        int expected_fatal_secondary = generated_secondary && generated_failure_part &&
                                       (body_failure || i == 0);
#else
        int expected_catch = !generated_failure_part || i == 0;
        int expected_normal = !generated_failure_part;
#endif
        if (generated_results[i] != 1 ||
                generated_status[i] != (generated_failure_part ? 91 : 0) ||
                generated_checks[i][0] != 1 ||
                generated_checks[i][1] != (unsigned)expected_catch ||
                generated_events[i][0] != 1 || generated_events[i][1] != 1 ||
                generated_events[i][2] != 1 ||
                generated_events[i][3] != (unsigned)expected_normal
#ifdef MEO_PROBE_AUTO_TASKS
                || generated_checks[i][2] != 1 || generated_checks[i][3] != 1 ||
                generated_native_opened[i] != 1 || generated_native_closed[i] != 1 ||
                generated_native_handle[i] ||
                generated_events[i][4] != (unsigned)expected_fatal_secondary
#endif
                ) {
            fputs("generated task finalizer, catch or status mismatch\n", stderr);
            return 0;
        }
    }
    return 1;
}
