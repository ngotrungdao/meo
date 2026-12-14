#define _GNU_SOURCE
#include "../../native/archive/native_archive.h"
#include "native_linux_link.h"
#include "../../toolchain/tcc_linux.h"
#include "../../target/target.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static char *join_path(const char *directory, const char *name) {
    size_t a = strlen(directory), b = strlen(name);
    if (b > SIZE_MAX - 2 || a > SIZE_MAX - b - 2)
        return NULL;
    char *result = malloc(a + b + 2);
    if (result)
        sprintf(result, "%s/%s", directory, name);
    return result;
}

static int close_fd(int *fd) {
    if (*fd < 0)
        return 1;
    int status = close(*fd);
    *fd = -1;
    if (status)
        fputs("could not close native linking descriptor\n", stderr);
    return !status;
}

static int read_file(const char *path, unsigned char **result, size_t *result_size) {
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    unsigned char *data = NULL;
    size_t offset = 0, size = 0;
    int ok = 0;
    struct stat info;
    if (fd < 0 || fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size < 0 ||
        (uintmax_t)info.st_size > SIZE_MAX)
        goto cleanup;
    size = (size_t)info.st_size;
    data = malloc(size ? size : 1);
    if (!data)
        goto cleanup;
    while (offset < size) {
        size_t chunk = size - offset > 1048576 ? 1048576 : size - offset;
        ssize_t got = read(fd, data + offset, chunk);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0)
            goto cleanup;
        offset += (size_t)got;
    }
    ok = 1;
cleanup:
    if (!close_fd(&fd))
        ok = 0;
    if (ok) {
        *result = data;
        *result_size = size;
    } else {
        free(data);
        fprintf(stderr, "could not read native linking file '%s'\n", path);
    }
    return ok;
}

static int run_backend(char *const *arguments, const int *fds, size_t fd_count,
                       const LinuxNativeSnapshots *snapshots, const char *diagnostics) {
    int captured = -1;
    if (diagnostics) {
        captured = open(diagnostics, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (captured < 0) {
            fputs("could not capture native backend diagnostics\n", stderr);
            return -1;
        }
    }
    pid_t child = fork();
    if (!child) {
        if (captured >= 0) {
            if (dup2(captured, STDERR_FILENO) < 0 ||
                fcntl(STDERR_FILENO, F_SETFD, 0) < 0)
                _exit(127);
        }
        for (size_t i = 0; i < fd_count; ++i) {
            int flags, status;
            do {
                flags = fcntl(fds[i], F_GETFD);
            } while (flags < 0 && errno == EINTR);
            if (flags < 0)
                _exit(127);
            do {
                status = fcntl(fds[i], F_SETFD, flags & ~FD_CLOEXEC);
            } while (status < 0 && errno == EINTR);
            if (status < 0)
                _exit(127);
        }
        if (!vo4_inherit_linux_snapshots(snapshots))
            _exit(127);
        execvp(arguments[0], arguments);
        {
            static const char message[] = "could not start native linking backend\n";
            (void)write(STDERR_FILENO, message, sizeof(message) - 1);
        }
        _exit(127);
    }
    int closed = close_fd(&captured), status;
    if (child < 0) {
        fputs("could not start native linking backend\n", stderr);
        return -1;
    }
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited != child) {
        int error = errno;
        if (error != ECHILD) {
            do {
                waited = waitpid(child, &status, 0);
            } while (waited < 0 && errno == EINTR);
            if (waited != child && errno != ECHILD)
                fputs("could not reap native linking backend\n", stderr);
        }
        fputs("could not wait for native linking backend\n", stderr);
        return -1;
    }
    if (!closed || !WIFEXITED(status)) {
        fputs("native linking backend did not finish normally\n", stderr);
        return -1;
    }
    return WEXITSTATUS(status) == 0;
}

static void report_file(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "could not read backend diagnostics '%s'\n", path);
        return;
    }
    char buffer[4096];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), file)) != 0)
        if (fwrite(buffer, 1, count, stderr) != count)
            break;
    int ok = !ferror(file);
    if (fclose(file))
        ok = 0;
    if (!ok)
        fputs("could not read backend diagnostics\n", stderr);
}

static int remove_file(const char *path) {
    if (path && unlink(path) && errno != ENOENT) {
        fprintf(stderr, "could not remove native linking file '%s'\n", path);
        return 0;
    }
    return 1;
}

static int make_assembly(NativeSymbol *symbols, const char *prefix,
                         const unsigned char marker[32], int witness) {
    char *text = NULL;
    size_t length = 0;
    FILE *output = open_memstream(&text, &length);
    if (!output) {
        fputs("could not prepare native provider witnesses\n", stderr);
        return -1;
    }
    int ok = 1;
    if (ok && fputs(".data\n.balign 8\n", output) == EOF)
        ok = 0;
    if (ok && witness) {
        if (fputs(".byte ", output) == EOF)
            ok = 0;
        for (unsigned i = 0; i < 32; ++i)
            if (fprintf(output, "%s%u", i ? "," : "", marker[i]) < 0)
                ok = 0;
        if (fputc('\n', output) == EOF)
            ok = 0;
    }
    size_t index = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++index) {
        if (fprintf(output, ".quad %s\n", symbol->name) < 0 ||
            (witness && fprintf(output, ".quad %s%zu\n", prefix, index) < 0))
            ok = 0;
        if (!witness && !strncmp(symbol->name, "__builtin_", 10) &&
            fprintf(output, ".text\n.globl %swrap_%zu\n.hidden %swrap_%zu\n"
                            "%swrap_%zu:\njmp %s\n.data\n",
                    prefix, index, prefix, index, prefix, index, symbol->name) < 0)
            ok = 0;
    }
    if (output && witness) {
        if (fputs(".byte ", output) == EOF)
            ok = 0;
        for (unsigned i = 0; i < 32; ++i)
            if (fprintf(output, "%s%u", i ? "," : "", marker[i] ^ 255) < 0)
                ok = 0;
        if (fputc('\n', output) == EOF)
            ok = 0;
    }
    if (output && fclose(output))
        ok = 0;
    int fd = ok ? vo4_seal_linux_buffer((const unsigned char *)text, length) : -1;
    free(text);
    if (fd < 0)
        fputs("could not prepare native provider witnesses\n", stderr);
    return fd;
}

static int random_marker(unsigned char marker[32]) {
    size_t offset = 0;
    while (offset < 32) {
        ssize_t got = getrandom(marker + offset, 32 - offset, 0);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0) {
            fputs("could not generate native provider witness\n", stderr);
            return 0;
        }
        offset += (size_t)got;
    }
    return 1;
}

int vo4_link_linux_native(const char *source, const char *output, FILE *symbol_file,
                          const LinuxNativeSnapshots *snapshots) {
    Vo4LinuxCToolchain toolchain = vo4_linux_c_toolchain();
    const Vo4Target *target = vo4_current_target();
    const char *backend = toolchain.executable;
    if (!target->mark_static_providers || !target->verify_static_providers ||
        !target->verify_dynamic_dependencies) {
        fputs("target does not support native provider verification\n", stderr);
        return 0;
    }
    const char *temp = getenv("TMPDIR");
    if (!temp || !*temp)
        temp = "/tmp";
    char *directory = join_path(temp, "vo4-native-link-XXXXXX");
    char *object = NULL, *partial = NULL, *probe = NULL, *diagnostics = NULL;
    unsigned char *data = NULL, *marked = NULL;
    size_t size = 0, marked_size = 0, symbol_count = 0, required_count = 0, library_count = 0;
    NativeSymbol *symbols = NULL, *shared_symbols = NULL;
    int generated_fd = -1, anchor_fd = -1, marked_fd = -1, witness_fd = -1;
    char (*paths)[48] = NULL;
    char **arguments = NULL, **defines = NULL, **compile = NULL;
    char **shared_links = NULL, **shared_options = NULL, *shared_dir = NULL;
    const char **required = NULL;
    unsigned char *used = NULL;
    size_t define_count = 0;
    int created = 0, shared_dir_created = 0, ok = 0;
    if (!directory || !mkdtemp(directory))
        goto cleanup;
    created = 1;
    object = join_path(directory, "generated.o");
    partial = join_path(directory, "partial.o");
    probe = join_path(directory, "probe.o");
    diagnostics = join_path(directory, "diagnostics");
    if (!object || !partial || !probe || !diagnostics || !native_read_symbols(symbol_file, &symbols))
        goto cleanup;
    NativeSymbol **cursor = &symbols;
    while (*cursor) {
        NativeSymbol *symbol = *cursor;
        if (!symbol->called) {
            *cursor = symbol->next;
            symbol->next = NULL;
            native_free_symbols(symbol);
        } else {
            ++symbol_count;
            cursor = &symbol->next;
        }
    }
    if (symbol_count && !vo4_linux_snapshot_count(snapshots)) {
        fputs("external functions require explicitly supplied native libraries\n", stderr);
        goto cleanup;
    }
    library_count = vo4_linux_snapshot_count(snapshots);
    const LinuxNativeSnapshotKind *kinds = vo4_linux_snapshot_kinds(snapshots);
    const unsigned char *unnamed = vo4_linux_snapshot_unnamed(snapshots);
    if (library_count > SIZE_MAX / sizeof(*required) ||
        !(required = calloc(library_count ? library_count : 1, sizeof(*required))) ||
        !(used = calloc(library_count ? library_count : 1, sizeof(*used))))
        goto cleanup;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        size_t provider;
        if (!vo4_linux_snapshot_provider(snapshots, symbol->name, &provider)) {
            fprintf(stderr, "could not identify native provider for '%s'\n", symbol->name);
            goto cleanup;
        }
        if (kinds[provider] == VO4_LINUX_NATIVE_SHARED) {
            symbol->linux_shared = 1;
            used[provider] = 1;
        }
    }
    for (size_t i = 0; i < library_count; ++i) {
        if (kinds[i] != VO4_LINUX_NATIVE_SHARED)
            continue;
        const char *name = vo4_linux_snapshot_link_name(snapshots, i);
        if (!name) {
            fputs("could not identify shared library dependency name\n", stderr);
            goto cleanup;
        }
        for (size_t j = 0; j < i; ++j)
            if (kinds[j] == VO4_LINUX_NATIVE_SHARED &&
                !strcmp(name, vo4_linux_snapshot_link_name(snapshots, j))) {
                fprintf(stderr, "multiple native shared libraries have dependency name '%s'\n", name);
                goto cleanup;
            }
        if (used[i])
            required[required_count++] = name;
    }
    unsigned char marker[32];
    if (!random_marker(marker))
        goto cleanup;
    char prefix[96] = "__vo4_native_origin_";
    static const char digits[] = "0123456789abcdef";
    size_t at = strlen(prefix);
    for (unsigned i = 0; i < sizeof(marker); ++i) {
        prefix[at++] = digits[marker[i] >> 4];
        prefix[at++] = digits[marker[i] & 15];
    }
    prefix[at++] = '_';
    prefix[at] = 0;
    if (symbol_count > SIZE_MAX / sizeof(*defines) ||
        symbol_count > SIZE_MAX / sizeof(*compile) - 8)
        goto cleanup;
    defines = calloc(symbol_count ? symbol_count : 1, sizeof(*defines));
    compile = calloc(symbol_count + 8, sizeof(*compile));
    if (!defines || !compile)
        goto cleanup;
    size_t n = 0, index = 0;
    compile[n++] = (char *)backend;
    compile[n++] = (char *)toolchain.c_standard;
    compile[n++] = "-fno-builtin";
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++index) {
        if (strncmp(symbol->name, "__builtin_", 10))
            continue;
        size_t length = strlen(symbol->name);
        if (length > SIZE_MAX - strlen(prefix) - 48)
            goto cleanup;
        defines[define_count] = malloc(length + strlen(prefix) + 48);
        if (!defines[define_count])
            goto cleanup;
        sprintf(defines[define_count], "-D%s=%swrap_%zu", symbol->name, prefix, index);
        compile[n++] = defines[define_count++];
    }
    compile[n++] = "-c";
    compile[n++] = "-o";
    compile[n++] = object;
    compile[n++] = (char *)source;
    compile[n] = NULL;
    if (run_backend(compile, NULL, 0, NULL, NULL) != 1 || !read_file(object, &data, &size) ||
        !target->inspect_object(data, size, symbols, VO4_OBJECT_GENERATED))
        goto cleanup;
    generated_fd = vo4_seal_linux_buffer(data, size);
    free(data);
    data = NULL;
    if (generated_fd < 0)
        goto cleanup;
    char generated_path[48];
    snprintf(generated_path, sizeof(generated_path), "/proc/self/fd/%d", generated_fd);
    char *mode = "binary";
    char *check[] = {(char *)backend, "-r", "-o", probe, "-x", mode, generated_path, "-x", "none", NULL};
    int mode_result = run_backend(check, &generated_fd, 1, NULL, diagnostics);
    if (mode_result < 0)
        goto cleanup;
    if (!mode_result) {
        if (!remove_file(probe))
            goto cleanup;
        mode = "none";
        check[5] = mode;
        if (run_backend(check, &generated_fd, 1, NULL, NULL) != 1) {
            report_file(diagnostics);
            fputs("native backend cannot link sealed object files\n", stderr);
            goto cleanup;
        }
    }
    anchor_fd = make_assembly(symbols, prefix, marker, 0);
    if (anchor_fd < 0)
        goto cleanup;
    /* Only static providers can be witnessed by final executable addresses. */
    NativeSymbol **shared_cursor = &shared_symbols;
    cursor = &symbols;
    symbol_count = 0;
    while (*cursor) {
        NativeSymbol *symbol = *cursor;
        if (symbol->linux_shared) {
            *cursor = symbol->next;
            symbol->next = NULL;
            *shared_cursor = symbol;
            shared_cursor = &symbol->next;
        } else {
            ++symbol_count;
            cursor = &symbol->next;
        }
    }
    if (library_count > (SIZE_MAX / sizeof(*paths)) - 2 ||
        library_count > ((SIZE_MAX / sizeof(*arguments)) - 20) / 3 ||
        library_count > SIZE_MAX / sizeof(*shared_links))
        goto cleanup;
    paths = calloc(library_count + 2, sizeof(*paths));
    arguments = calloc(library_count * 3 + 20, sizeof(*arguments));
    if (!paths || !arguments)
        goto cleanup;
    const int *library_fds = vo4_linux_snapshot_fds(snapshots);
    snprintf(paths[0], sizeof(paths[0]), "/proc/self/fd/%d", generated_fd);
    snprintf(paths[1], sizeof(paths[1]), "/proc/self/fd/%d", anchor_fd);
    n = 0;
    arguments[n++] = (char *)backend;
    arguments[n++] = "-r";
    arguments[n++] = "-o";
    arguments[n++] = partial;
    arguments[n++] = "-x";
    arguments[n++] = mode;
    arguments[n++] = paths[0];
    arguments[n++] = "-x";
    arguments[n++] = "assembler";
    arguments[n++] = paths[1];
    arguments[n++] = "-x";
    arguments[n++] = mode;
    for (size_t i = 0; i < library_count; ++i) {
        snprintf(paths[i + 2], sizeof(paths[i + 2]), "/proc/self/fd/%d", library_fds[i]);
        if (kinds[i] == VO4_LINUX_NATIVE_ARCHIVE)
            arguments[n++] = paths[i + 2];
    }
    arguments[n++] = "-x";
    arguments[n++] = "none";
    arguments[n] = NULL;
    int inputs[] = {generated_fd, anchor_fd};
    if (run_backend(arguments, inputs, 2, snapshots, NULL) != 1 ||
        !read_file(partial, &data, &size) ||
        !target->mark_static_providers(data, size, symbols, prefix, &marked, &marked_size))
        goto cleanup;
    free(data);
    data = NULL;
    marked_fd = vo4_seal_linux_buffer(marked, marked_size);
    free(marked);
    marked = NULL;
    if (marked_fd < 0)
        goto cleanup;
    witness_fd = make_assembly(symbols, prefix, marker, 1);
    if (witness_fd < 0)
        goto cleanup;
    for (size_t i = 0; i < library_count; ++i) {
        if (kinds[i] != VO4_LINUX_NATIVE_SHARED || !unnamed[i])
            continue;
        const char *name = vo4_linux_snapshot_link_name(snapshots, i);
        if (!shared_dir) {
            shared_dir = join_path(directory, "shared");
            shared_links = calloc(library_count, sizeof(*shared_links));
            shared_options = calloc(library_count, sizeof(*shared_options));
            if (!shared_dir || !shared_links || !shared_options || mkdir(shared_dir, 0700)) {
                fputs("could not prepare unnamed shared-library snapshots\n", stderr);
                goto cleanup;
            }
            shared_dir_created = 1;
        }
        shared_links[i] = join_path(shared_dir, name);
        size_t length = strlen(name);
        if (!shared_links[i] || length > SIZE_MAX - 4 ||
            !(shared_options[i] = malloc(length + 4))) {
            fputs("could not prepare unnamed shared-library snapshot path\n", stderr);
            goto cleanup;
        }
        /* -l: records the basename while the private symlink targets the sealed fd. */
        sprintf(shared_options[i], "-l:%s", name);
        if (symlink(paths[i + 2], shared_links[i])) {
            fprintf(stderr, "could not stage unnamed shared library '%s': %s\n", name, strerror(errno));
            goto cleanup;
        }
    }
    char marked_path[48], witness_path[48];
    snprintf(marked_path, sizeof(marked_path), "/proc/self/fd/%d", marked_fd);
    snprintf(witness_path, sizeof(witness_path), "/proc/self/fd/%d", witness_fd);
    n = 0;
    arguments[n++] = (char *)backend;
    arguments[n++] = "-o";
    arguments[n++] = (char *)output;
    arguments[n++] = "-x";
    arguments[n++] = mode;
    arguments[n++] = marked_path;
    arguments[n++] = "-x";
    arguments[n++] = "assembler";
    arguments[n++] = witness_path;
    if (shared_dir) {
        arguments[n++] = "-L";
        arguments[n++] = shared_dir;
    }
    for (size_t i = 0; i < library_count; ++i) {
        if (kinds[i] != VO4_LINUX_NATIVE_SHARED)
            continue;
        arguments[n++] = "-x";
        arguments[n++] = unnamed[i] ? "none" : mode;
        arguments[n++] = unnamed[i] ? shared_options[i] : paths[i + 2];
    }
    arguments[n++] = "-x";
    arguments[n++] = "none";
    arguments[n++] = "-lm";
    arguments[n] = NULL;
    int final_inputs[] = {marked_fd, witness_fd};
    if (run_backend(arguments, final_inputs, 2, snapshots, NULL) != 1 || !read_file(output, &data, &size) ||
        !target->verify_static_providers(data, size, marker, symbol_count)) {
        fputs("could not verify native symbol providers in linked executable\n", stderr);
        goto cleanup;
    }
    if (!target->verify_dynamic_dependencies(data, size, required, required_count)) {
        fputs("could not verify native executable dependencies\n", stderr);
        goto cleanup;
    }
    ok = 1;
cleanup:
    if (!close_fd(&witness_fd)) ok = 0;
    if (!close_fd(&marked_fd)) ok = 0;
    if (!close_fd(&anchor_fd)) ok = 0;
    if (!close_fd(&generated_fd)) ok = 0;
    free(data);
    free(marked);
    for (size_t i = 0; i < define_count; ++i)
        free(defines[i]);
    free(defines);
    free(compile);
    free(arguments);
    free(paths);
    free(used);
    free(required);
    native_free_symbols(symbols);
    native_free_symbols(shared_symbols);
    for (size_t i = 0; i < library_count; ++i) {
        if (shared_links && !remove_file(shared_links[i])) ok = 0;
        if (shared_links) free(shared_links[i]);
        if (shared_options) free(shared_options[i]);
    }
    free(shared_links);
    free(shared_options);
    if (shared_dir_created && rmdir(shared_dir)) {
        fputs("could not remove unnamed shared-library snapshot directory\n", stderr);
        ok = 0;
    }
    free(shared_dir);
    if (created) {
        if (!remove_file(object)) ok = 0;
        if (!remove_file(partial)) ok = 0;
        if (!remove_file(probe)) ok = 0;
        if (!remove_file(diagnostics)) ok = 0;
        if (rmdir(directory)) {
            fputs("could not remove native linking directory\n", stderr);
            ok = 0;
        }
    }
    free(diagnostics);
    free(probe);
    free(partial);
    free(object);
    free(directory);
    if (!ok)
        fputs("native executable linking failed\n", stderr);
    return ok;
}
