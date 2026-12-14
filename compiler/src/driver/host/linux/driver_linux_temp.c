#define _XOPEN_SOURCE 700
#include "driver_linux_temp.h"
#include <fcntl.h>
#include <unistd.h>

int driver_linux_open_source_files(LinuxSourceFiles *files) {
    files->generated = tmpfile();
    files->declarations = tmpfile();
    files->symbols = tmpfile();
    return files->generated && files->declarations && files->symbols &&
           !fcntl(fileno(files->generated), F_SETFD, FD_CLOEXEC) &&
           !fcntl(fileno(files->declarations), F_SETFD, FD_CLOEXEC) &&
           !fcntl(fileno(files->symbols), F_SETFD, FD_CLOEXEC);
}

int driver_linux_close_source_files(LinuxSourceFiles *files) {
    int ok = 1;
    if (files->generated && fclose(files->generated)) {
        fputs("could not close generated C file\n", stderr);
        ok = 0;
    }
    files->generated = NULL;
    if (files->declarations && fclose(files->declarations)) {
        fputs("could not close temporary declaration file\n", stderr);
        ok = 0;
    }
    files->declarations = NULL;
    if (files->symbols && fclose(files->symbols)) {
        fputs("could not close temporary symbol file\n", stderr);
        ok = 0;
    }
    files->symbols = NULL;
    return ok;
}
