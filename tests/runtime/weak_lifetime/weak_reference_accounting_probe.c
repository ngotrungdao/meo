#define main meo_sample_main
#include "program.c"
#undef main

static const MeoTypeInfo meo_weak_accounting_probe_type = {
    sizeof(MeoObject), NULL, NULL
#ifdef MEO_RUNTIME_VALIDATE
    , NULL
#endif
};

int main(int argc, char **argv) {
    MeoObject *object = meo_allocate_object(&meo_weak_accounting_probe_type);
    if (!object)
        return 2;

    MeoWeakControl *first = meo_weak_acquire(object);
    if (!first)
        return 3;
    MeoOwner first_owner;
    MeoWeakControl *second = NULL;
    MeoOwner second_owner;
    meo_track_weak(&first_owner, &first);

    if (argc > 1 && argv[1][0] == 'o') {
        ++first->weak_count;
    } else {
        second = first;
        meo_track_weak(&second_owner, &second);
    }

    meo_validate_runtime(1);
    return 0;
}
