#ifndef MEO_ARCHIVE_TEST_STAGE_H
#define MEO_ARCHIVE_TEST_STAGE_H
#include <errno.h>
/* Deliberately bounded fake file for fault injection. */
typedef struct {
    unsigned char storage[16384];
    size_t written, calls, fail_write;
    int fail_readback;
} TestArchive;

static int test_append(void *context, const unsigned char *bytes, size_t size) {
    TestArchive *file = context;
    if (size > sizeof(file->storage) - file->written)
        return 0;
    if (++file->calls == file->fail_write) {
        /* Partial writes leave an unpublished prefix even on ENOSPC.
           Cancellation during the last chunk has the same cleanup path. */
        memcpy(file->storage + file->written, bytes, size / 2);
        file->written += size / 2;
        errno = file->fail_write == 5 ? EINTR : ENOSPC;
        return 0;
    }
    memcpy(file->storage + file->written, bytes, size);
    file->written += size;
    return 1;
}

static unsigned char *test_finish(void *context, size_t size) {
    TestArchive *file = context;
    if (file->fail_readback == 2)
        file->storage[size - 2] ^= 1;
    return file->fail_readback == 1 || file->written != size ? NULL : file->storage;
}
#endif
