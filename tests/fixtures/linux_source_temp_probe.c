#define _XOPEN_SOURCE 700
#include "host/linux/driver_linux_temp.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

static int fail_create, fail_setup, fail_close;
static int creates, setups, closes, descriptors[3], descriptor_count;

static FILE *probe_tmpfile(void) {
    FILE *stream;
    if (++creates == fail_create)
        return NULL;
    stream = tmpfile();
    if (stream)
        descriptors[descriptor_count++] = fileno(stream);
    return stream;
}

static int probe_fcntl(int fd, int command, int flags) {
    if (++setups == fail_setup)
        return -1;
    return fcntl(fd, command, flags);
}

static int probe_fclose(FILE *stream) {
    int result = fclose(stream);
    return ++closes == fail_close ? EOF : result;
}

#define tmpfile probe_tmpfile
#define fcntl probe_fcntl
#define fclose probe_fclose
#include "../../compiler/src/driver/host/linux/driver_linux_temp.c"
#undef tmpfile
#undef fcntl
#undef fclose

static int run_case(int create, int setup, int close) {
    LinuxSourceFiles files = {0};
    int opened, closed;
    creates = setups = closes = descriptor_count = 0;
    fail_create = create;
    fail_setup = setup;
    fail_close = close;
    opened = driver_linux_open_source_files(&files);
    if (!!opened != !(create || setup))
        return 0;
    if (opened) {
        for (int i = 0; i < descriptor_count; ++i) {
            int flags = fcntl(descriptors[i], F_GETFD);
            if (flags < 0 || !(flags & FD_CLOEXEC))
                return 0;
        }
    }
    closed = driver_linux_close_source_files(&files);
    if (!!closed != !close || closes != descriptor_count ||
        files.generated || files.declarations || files.symbols)
        return 0;
    for (int i = 0; i < descriptor_count; ++i) {
        errno = 0;
        if (fcntl(descriptors[i], F_GETFD) != -1 || errno != EBADF)
            return 0;
    }
    return driver_linux_close_source_files(&files);
}

int main(void) {
    if (!run_case(0, 0, 0))
        return 1;
    for (int i = 1; i <= 3; ++i) {
        if (!run_case(i, 0, 0) || !run_case(0, i, 0) || !run_case(0, 0, i)) {
            fprintf(stderr, "Linux temporary source files failure case %d failed\n", i);
            return 1;
        }
    }
    return 0;
}
