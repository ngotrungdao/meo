#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *live[1024];
static size_t live_count;
static int fail_stage = -1;
static int fail_part;
static int secondary;
static int fail_generated_throw;
static int fail_next_malloc;
static unsigned events[5];
static unsigned checked_calls[2];

static size_t find_live(void *pointer) {
    for (size_t i = 0; i < live_count; ++i)
        if (live[i] == pointer)
            return i;
    fputs("generated cleanup probe: unknown allocation\n", stderr);
    abort();
}

static void track(void *pointer) {
    if (!pointer)
        return;
    if (live_count == sizeof(live) / sizeof(live[0])) {
        fputs("generated cleanup probe: ledger full\n", stderr);
        abort();
    }
    live[live_count++] = pointer;
}

static void *tracked_malloc(size_t size) {
    if (fail_next_malloc) {
        fail_next_malloc = 0;
        return NULL;
    }
    void *result = malloc(size);
    track(result);
    return result;
}

static void *tracked_calloc(size_t count, size_t size) {
    void *result = calloc(count, size);
    track(result);
    return result;
}

static void *tracked_realloc(void *old, size_t size) {
    if (old && !size)
        abort();
    int was_null = old == NULL;
    size_t index = was_null ? 0 : find_live(old);
    void *result = realloc(old, size);
    if (result) {
        if (was_null)
            track(result);
        else
            live[index] = result;
    }
    return result;
}

static void tracked_free(void *pointer) {
    if (pointer) {
        size_t index = find_live(pointer);
        live[index] = live[--live_count];
        free(pointer);
    }
}

#define malloc tracked_malloc
#define calloc tracked_calloc
#define realloc tracked_realloc
#define free tracked_free
#define main meo_generated_program_main
#include "program.c"
#undef main
#undef free
#undef realloc
#undef calloc
#undef malloc

static MeoExceptionRecord *observed_primary;
static void *observed_payload;

static void report_generated_fatal(void) {
    if (!fail_next_malloc && !live_count && checked_calls[0] == 1 && checked_calls[1] == 0 &&
            !events[0] && !events[1] && !events[2] && !events[3] && !events[4])
        fputs("generated fatal control: finalizers skipped, ledger empty\n", stderr);
    else
        fputs("generated fatal control: unexpected state\n", stderr);
}

static MeoExceptionRecord *saved_primary(void) {
    for (MeoOwner *owner = meo_owners; owner; owner = owner->previous) {
        if (owner->drop_value == meo_exception_record_drop) {
            MeoExceptionRecord *record = *(MeoExceptionRecord **)owner->value_slot;
            if (record && record->name && strcmp(record->name, "Failure") == 0)
                return record;
        }
    }
    return NULL;
}

int64_t meo_probe_checked(int64_t stage) {
    if (stage < 0 || stage > 1 || ++checked_calls[stage] != 1)
        abort();
    MeoExceptionRecord *primary = saved_primary();
    void *primary_payload = primary ? primary->payload : NULL;
    int64_t primary_code = 0;
    if (primary) {
        if (!primary->payload)
            abort();
        memcpy(&primary_code, primary->payload, sizeof(primary_code));
    }
    if ((stage == 1 && fail_stage != 0 && fail_stage != 2 &&
         (!primary || primary_code != 42)) ||
            (stage == 0 && primary)) {
        fputs("generated cleanup probe: unexpected primary exception\n", stderr);
        abort();
    }
    if (stage == 1) {
        observed_primary = primary;
        observed_payload = primary_payload;
    }

    int fail_here = stage == fail_stage || fail_stage == 2;
    MeoExceptionRecord *record = fail_here && fail_part == 1 ?
        NULL : tracked_calloc(1, sizeof(*record));
    int64_t result = 0;
    if (!record) {
        result = 91;
    } else {
        record->payload = fail_here && fail_part == 2 ?
            NULL : tracked_malloc(sizeof(int64_t));
        if (!record->payload)
            result = 91;
#ifdef MEO_PROBE_BREAK_CHECKED_FREE
        if (!(fail_here && fail_part == 2))
#endif
            meo_exception_record_drop(&record);
    }
    if (saved_primary() != primary ||
            (primary && (primary->payload != primary_payload ||
                         memcmp(primary->payload, &primary_code, sizeof(primary_code)) != 0))) {
        fputs("generated cleanup probe: primary exception changed\n", stderr);
        abort();
    }
    if (stage == 0 && fail_generated_throw)
        fail_next_malloc = 1;
    return result;
}

int64_t meo_probe_secondary(void) {
    return secondary;
}

void meo_probe_event(int64_t event) {
    size_t index;
    switch (event) {
        case 1: index = 0; break;
        case 2: index = 1; break;
        case 4: index = 2; break;
        case 3: index = 4; break;
        case 42:
            if (!meo_catch_context || meo_catch_context->record != observed_primary ||
                    !observed_primary || observed_primary->payload != observed_payload) {
                fputs("generated cleanup probe: catch lost primary identity\n", stderr);
                abort();
            }
            index = 3;
            break;
        default: fputs("generated cleanup probe: unexpected event\n", stderr); abort();
    }
#ifdef MEO_PROBE_BREAK_FINALIZER_EVENT
    if (event == 1)
        return;
#endif
    ++events[index];
}

int main(int argc, char **argv) {
    if (argc != 4 && argc != 5) {
        fputs("usage: probe <stage -1..2> <part 0..2> <secondary 0..1> [generated-fatal]\n", stderr);
        return 2;
    }
    char *end;
    long stage = strtol(argv[1], &end, 10);
    if (!*argv[1] || *end || stage < -1 || stage > 2)
        return 2;
    fail_stage = (int)stage;
    long part = strtol(argv[2], &end, 10);
    if (!*argv[2] || *end || part < 0 || part > 2 || (stage == -1) != (part == 0) ||
            (stage == 2 && part != 1))
        return 2;
    fail_part = (int)part;
    long secondary_value = strtol(argv[3], &end, 10);
    if (!*argv[3] || *end || secondary_value < 0 || secondary_value > 1)
        return 2;
    secondary = (int)secondary_value;
    if (argc == 5) {
        if (strcmp(argv[4], "generated-fatal") != 0 || stage != -1 || secondary ||
                atexit(report_generated_fatal) != 0)
            return 2;
        fail_generated_throw = 1;
    }
    if (meo_generated_program_main() != 0)
        return 1;
    if (live_count || meo_owners || meo_exception_frames || meo_pending_exception || meo_catch_context) {
        fprintf(stderr, "generated cleanup incomplete: live=%zu\n", live_count);
        return 1;
    }
    if (checked_calls[0] != 1 || checked_calls[1] != 1 ||
            events[0] != 1 || events[1] != 1 || events[2] != 1 ||
            events[3] != (unsigned)(fail_stage == -1) ||
            events[4] != (unsigned)(fail_stage == -1 || fail_stage == 1)) {
        fputs("generated cleanup probe: wrong finalizer or catch counts\n", stderr);
        return 1;
    }
    puts("PASS generated cleanup adapter");
    return 0;
}
