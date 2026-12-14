#define main vo4_sample_main
#include "program.c"
#undef main

static const VoTypeInfo vo_weak_accounting_probe_type = {
    sizeof(VoObject), NULL, NULL
#ifdef VO4_RUNTIME_VALIDATE
    , NULL
#endif
};

int main(int argc, char **argv) {
    VoObject *object = vo_allocate_object(&vo_weak_accounting_probe_type);
    if (!object)
        return 2;

    VoWeakControl *first = vo_weak_acquire(object);
    if (!first)
        return 3;
    VoOwner first_owner;
    VoWeakControl *second = NULL;
    VoOwner second_owner;
    vo_track_weak(&first_owner, &first);

    if (argc > 1 && argv[1][0] == 'o') {
        ++first->weak_count;
    } else {
        second = first;
        vo_track_weak(&second_owner, &second);
    }

    vo_validate_runtime(1);
    return 0;
}
