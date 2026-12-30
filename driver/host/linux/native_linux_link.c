#define _GNU_SOURCE
#include "native_linux_link.h"
#include "unit_arguments.h"
#include "../../toolchain/clang_linux.h"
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
        if (!meo_inherit_linux_snapshots(snapshots))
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

static int run_final_link(char **arguments, const int *fds, size_t fd_count,
                          const LinuxNativeSnapshots *snapshots, const char *diagnostics) {
    char **args = unit_arguments(arguments);
    if (!args) return -1;
    int result = run_backend(args, fds, fd_count, snapshots, diagnostics);
    if (args != arguments) free(args);
    return result;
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

static int make_assembly(const MeoTarget *target, NativeSymbol *symbols, const char *prefix,
                         const unsigned char marker[32], int witness, int strict) {
    char *text = NULL;
    size_t length = 0;
    FILE *output = open_memstream(&text, &length);
    if (!output) {
        fputs("could not prepare native provider witnesses\n", stderr);
        return -1;
    }
    int ok = target->write_provider_assembly(output, symbols, prefix, marker, witness);
    if (strict && fputs(".weak _start\n_start:\n", output) == EOF)
        ok = 0;
    if (output && fclose(output))
        ok = 0;
    int fd = ok ? meo_seal_linux_buffer((const unsigned char *)text, length) : -1;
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

static int shared_link_needs_strict_probe(const MeoLinuxClangToolchain *toolchain,
                                          const char *output, const char *diagnostics) {
    static const char source[] =
        "extern void meo_strict_link_probe_missing(void);\n"
        "void meo_strict_link_probe(void) { meo_strict_link_probe_missing(); }\n";
    int fd = meo_seal_linux_buffer((const unsigned char *)source, sizeof(source) - 1);
    if (fd < 0)
        return -1;
    char path[48];
    snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
    char *arguments[] = {(char *)toolchain->executable, "-fuse-ld=lld",
                         "-shared", "-fPIC", "-Wl,-z,defs",
                         "-x", "c", path, "-o", (char *)output, NULL};
    int result = run_backend(arguments, &fd, 1, NULL, diagnostics);
    if (!close_fd(&fd))
        return -1;
    if (result == 0) {
        unsigned char *data = NULL;
        size_t size = 0;
        if (!read_file(diagnostics, &data, &size))
            return -1;
        static const char missing[] = "meo_strict_link_probe_missing";
        int found = 0;
        for (size_t i = 0; i + sizeof(missing) - 1 <= size; ++i)
            if (!memcmp(data + i, missing, sizeof(missing) - 1)) {
                found = 1;
                break;
            }
        free(data);
        if (!found) {
            char *fallback[] = {(char *)toolchain->executable, "-fuse-ld=lld",
                                "-shared", "-fPIC", "-x", "c", path,
                                "-o", (char *)output, NULL};
            /* The descriptor is needed again when the backend rejects -z defs. */
            fd = meo_seal_linux_buffer((const unsigned char *)source, sizeof(source) - 1);
            if (fd < 0)
                return -1;
            snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
            result = run_backend(fallback, &fd, 1, NULL, diagnostics);
            if (!close_fd(&fd))
                return -1;
            if (result != 1) {
                report_file(diagnostics);
                fputs("could not verify strict shared-library linker behavior\n", stderr);
                return -1;
            }
        }
    }
    if (result < 0 || !remove_file(output))
        return -1;
    return result;
}

static int link_linux_native(const char *source, const char *output, FILE *symbol_file,
                             const LinuxNativeSnapshots *snapshots, const char *soname,
                             MeoBuildProfile profile) {
    MeoLinuxClangToolchain toolchain = meo_linux_clang_toolchain();
    const MeoTarget *target = meo_current_target();
    if (!target->mark_static_providers || !target->verify_static_providers ||
        !target->verify_dynamic_dependencies || !target->write_provider_assembly) {
        fputs("target does not support native provider verification\n", stderr);
        return 0;
    }
    const char *temp = getenv("TMPDIR");
    if (!temp || !*temp)
        temp = "/tmp";
    char *directory = join_path(temp, "meo-native-link-XXXXXX");
    char *object = NULL, *partial = NULL, *probe = NULL, *diagnostics = NULL;
    unsigned char *data = NULL, *marked = NULL;
    size_t size = 0, marked_size = 0, symbol_count = 0, required_count = 0, library_count = 0;
    NativeSymbol *symbols = NULL, *shared_symbols = NULL;
    int generated_fd = -1, anchor_fd = -1, marked_fd = -1, witness_fd = -1;
    int strict_fd = -1, strict_library_fd = -1;
    MeoLinuxNativeInput *native_inputs = NULL;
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
    if (symbol_count && !meo_linux_snapshot_count(snapshots)) {
        fputs("external functions require explicitly supplied native libraries\n", stderr);
        goto cleanup;
    }
    library_count = meo_linux_snapshot_count(snapshots);
    const LinuxNativeSnapshotKind *kinds = meo_linux_snapshot_kinds(snapshots);
    const unsigned char *unnamed = meo_linux_snapshot_unnamed(snapshots);
    if (library_count > SIZE_MAX / sizeof(*required) ||
        !(required = calloc(library_count ? library_count : 1, sizeof(*required))) ||
        !(used = calloc(library_count ? library_count : 1, sizeof(*used))))
        goto cleanup;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        size_t provider;
        if (!meo_linux_snapshot_provider(snapshots, symbol->name, &provider)) {
            fprintf(stderr, "could not identify native provider for '%s'\n", symbol->name);
            goto cleanup;
        }
        if (kinds[provider] == MEO_LINUX_NATIVE_SHARED) {
            symbol->linux_shared = 1;
            used[provider] = 1;
        }
    }
    for (size_t i = 0; i < library_count; ++i) {
        if (kinds[i] != MEO_LINUX_NATIVE_SHARED)
            continue;
        const char *name = meo_linux_snapshot_link_name(snapshots, i);
        if (!name) {
            fputs("could not identify shared library dependency name\n", stderr);
            goto cleanup;
        }
        if (soname && !strcmp(name, soname + strlen("-Wl,-soname="))) {
            fprintf(stderr, "native shared library dependency '%s' conflicts with the output library\n", name);
            goto cleanup;
        }
        for (size_t j = 0; j < i; ++j)
            if (kinds[j] == MEO_LINUX_NATIVE_SHARED &&
                !strcmp(name, meo_linux_snapshot_link_name(snapshots, j))) {
                fprintf(stderr, "multiple native shared libraries have dependency name '%s'\n", name);
                goto cleanup;
            }
        if (used[i])
            required[required_count++] = name;
    }
    unsigned char marker[32];
    if (!random_marker(marker))
        goto cleanup;
    char prefix[96] = "__meo_native_origin_";
    static const char digits[] = "0123456789abcdef";
    size_t at = strlen(prefix);
    for (unsigned i = 0; i < sizeof(marker); ++i) {
        prefix[at++] = digits[marker[i] >> 4];
        prefix[at++] = digits[marker[i] & 15];
    }
    prefix[at++] = '_';
    prefix[at] = 0;
    /* Eight fixed slots including NULL, three debug options and two
       library flags appended below, even when no symbols are defined. */
    const size_t fixed_slots = 8 + 3 + 2;
    if (symbol_count > SIZE_MAX / sizeof(*defines) ||
        symbol_count > SIZE_MAX / sizeof(*compile) - fixed_slots)
        goto cleanup;
    defines = calloc(symbol_count ? symbol_count : 1, sizeof(*defines));
    compile = calloc(symbol_count + fixed_slots, sizeof(*compile));
    if (!defines || !compile)
        goto cleanup;
    size_t index = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++index) {
        if (strncmp(symbol->name, "__builtin_", 10))
            continue;
        size_t length = strlen(symbol->name);
        if (length > SIZE_MAX - strlen(prefix) - 48)
            goto cleanup;
        defines[define_count] = malloc(length + strlen(prefix) + 48);
        if (!defines[define_count])
            goto cleanup;
        if (!meo_linux_clang_native_builtin_define(defines[define_count], length + strlen(prefix) + 48,
                                                    symbol->name, prefix, index)) {
            fputs("could not construct native builtin option\n", stderr);
            free(defines[define_count]);
            defines[define_count] = NULL;
            goto cleanup;
        }
        ++define_count;
    }
    if (!meo_linux_clang_native_compile_command_profile(&toolchain, compile, symbol_count + fixed_slots,
                                                         source, object, defines, define_count,
                                                         profile)) {
        fputs("could not construct native compilation command\n", stderr);
        goto cleanup;
    }
    if (soname) {
        size_t count = 0;
        while (compile[count])
            ++count;
        compile[count++] = "-fPIC";
        compile[count++] = "-DMEO_LIBRARY_RUNTIME";
        compile[count] = NULL;
    }
    int compiled = run_backend(compile, NULL, 0, NULL, NULL);
    if (compiled != 1 || !read_file(object, &data, &size) ||
        !target->inspect_object(data, size, symbols, MEO_OBJECT_GENERATED))
        goto cleanup;
    generated_fd = meo_seal_linux_buffer(data, size);
    free(data);
    data = NULL;
    if (generated_fd < 0)
        goto cleanup;
    char generated_path[48];
    snprintf(generated_path, sizeof(generated_path), "/proc/self/fd/%d", generated_fd);
    MeoLinuxClangCommand check = meo_linux_clang_native_probe_command(&toolchain, probe, generated_path);
    if (run_backend(check.arguments, &generated_fd, 1, NULL, diagnostics) != 1) {
        report_file(diagnostics);
        fputs("Clang cannot link sealed object files\n", stderr);
        goto cleanup;
    }
    anchor_fd = make_assembly(target, symbols, prefix, marker, 0, 0);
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
    if (library_count > SIZE_MAX / sizeof(*native_inputs) ||
        library_count > ((SIZE_MAX / sizeof(*arguments)) - 26) / 3 ||
        library_count > SIZE_MAX / sizeof(*shared_links))
        goto cleanup;
    native_inputs = calloc(library_count ? library_count : 1, sizeof(*native_inputs));
    arguments = calloc(library_count * 3 + 26, sizeof(*arguments));
    if (!native_inputs || !arguments)
        goto cleanup;
    const int *library_fds = meo_linux_snapshot_fds(snapshots);
    char anchor_path[48];
    snprintf(anchor_path, sizeof(anchor_path), "/proc/self/fd/%d", anchor_fd);
    for (size_t i = 0; i < library_count; ++i) {
        snprintf(native_inputs[i].path, sizeof(native_inputs[i].path), "/proc/self/fd/%d", library_fds[i]);
        native_inputs[i].shared = kinds[i] == MEO_LINUX_NATIVE_SHARED;
    }
    size_t argument_capacity = library_count * 3 + 26;
    if (!meo_linux_clang_native_partial_command(&toolchain, arguments, argument_capacity, partial,
                                                generated_path, anchor_path, native_inputs, library_count)) {
        fputs("could not construct native partial-link command\n", stderr);
        goto cleanup;
    }
    int inputs[] = {generated_fd, anchor_fd};
    if (run_backend(arguments, inputs, 2, snapshots, NULL) != 1 ||
        !read_file(partial, &data, &size) ||
        !target->mark_static_providers(data, size, symbols, prefix, &marked, &marked_size))
        goto cleanup;
    free(data);
    data = NULL;
    marked_fd = meo_seal_linux_buffer(marked, marked_size);
    free(marked);
    marked = NULL;
    if (marked_fd < 0)
        goto cleanup;
    witness_fd = make_assembly(target, symbols, prefix, marker, 1, 0);
    if (witness_fd < 0)
        goto cleanup;
    for (size_t i = 0; i < library_count; ++i) {
        if (kinds[i] != MEO_LINUX_NATIVE_SHARED || !unnamed[i])
            continue;
        const char *name = meo_linux_snapshot_link_name(snapshots, i);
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
        if (!meo_linux_clang_native_shared_option(shared_options[i], length + 4, name)) {
            fputs("could not construct native shared-library option\n", stderr);
            goto cleanup;
        }
        native_inputs[i].link_option = shared_options[i];
        if (symlink(native_inputs[i].path, shared_links[i])) {
            fprintf(stderr, "could not stage unnamed shared library '%s': %s\n", name, strerror(errno));
            goto cleanup;
        }
    }
    char marked_path[48], witness_path[48];
    snprintf(marked_path, sizeof(marked_path), "/proc/self/fd/%d", marked_fd);
    snprintf(witness_path, sizeof(witness_path), "/proc/self/fd/%d", witness_fd);
    int final_inputs[] = {marked_fd, witness_fd};
    /* Both link commands use the same invocation's unit_arguments list. */
    const int with_units = meo_link_units.count != 0;
    int needs_strict_probe = 0;
    if (soname) {
        needs_strict_probe = shared_link_needs_strict_probe(&toolchain, probe, diagnostics);
        if (needs_strict_probe < 0)
            goto cleanup;
    }
    if (!meo_linux_clang_native_final_command(&toolchain, arguments, argument_capacity, output,
                                              marked_path, witness_path, shared_dir,
                                              native_inputs, library_count, with_units)) {
        fputs("could not construct native final-link command\n", stderr);
        goto cleanup;
    }
    if (soname) {
        size_t count = 0;
        while (count < argument_capacity && arguments[count])
            ++count;
        if (count + 6 >= argument_capacity) {
            fputs("could not construct shared-library linker options\n", stderr);
            goto cleanup;
        }
        arguments[count++] = "-shared";
        arguments[count++] = "-fPIC";
        arguments[count++] = "-Wl,-Bsymbolic";
        if (!needs_strict_probe)
            arguments[count++] = "-Wl,-z,defs";
        arguments[count++] = (char *)soname;
        if (target->os != MEO_TARGET_ANDROID)
            arguments[count++] = "-lpthread";
        arguments[count] = NULL;
    }
    /* NDK LLD defaults to Android RELR, which the origin verifier cannot inspect. */
    if (target->os == MEO_TARGET_ANDROID) {
        size_t count = 0;
        while (count < argument_capacity && arguments[count])
            ++count;
        if (count + 1 >= argument_capacity) {
            fputs("could not construct Android relocation option\n", stderr);
            goto cleanup;
        }
        arguments[count] = "-Wl,--pack-dyn-relocs=none";
        arguments[count + 1] = NULL;
    }
    if (run_final_link(arguments, final_inputs, 2, snapshots, NULL) != 1 || !read_file(output, &data, &size) ||
        !target->verify_static_providers(data, size, marker, symbol_count)) {
        fputs("could not verify native symbol providers in linked executable\n", stderr);
        goto cleanup;
    }
    if (!target->verify_dynamic_dependencies(data, size, required, required_count)) {
        fputs("could not verify native executable dependencies\n", stderr);
        goto cleanup;
    }
    if (needs_strict_probe) {
        /* The sealed provisional library supplies the backend's own runtime symbols. */
        strict_fd = make_assembly(target, symbols, prefix, marker, 1, 1);
        strict_library_fd = meo_seal_linux_buffer(data, size);
        if (strict_fd < 0 || strict_library_fd < 0)
            goto cleanup;
        char strict_path[48], strict_library_path[48];
        snprintf(strict_path, sizeof(strict_path), "/proc/self/fd/%d", strict_fd);
        snprintf(strict_library_path, sizeof(strict_library_path), "/proc/self/fd/%d", strict_library_fd);
        if (!meo_linux_clang_native_final_command(&toolchain, arguments, argument_capacity, probe,
                                                  marked_path, strict_path, shared_dir,
                                                  native_inputs, library_count, with_units)) {
            fputs("could not construct strict native dependency check\n", stderr);
            goto cleanup;
        }
        size_t count = 0;
        while (count < argument_capacity && arguments[count])
            ++count;
        if (count + 8 >= argument_capacity) {
            fputs("could not construct strict native dependency check\n", stderr);
            goto cleanup;
        }
        arguments[count++] = "-x";
        arguments[count++] = "none";
        arguments[count++] = strict_library_path;
        arguments[count++] = "-x";
        arguments[count++] = "none";
        arguments[count++] = "-nostdlib";
        arguments[count++] = "-lc";
        arguments[count++] = "-lpthread";
        arguments[count] = NULL;
        int strict_inputs[] = {marked_fd, strict_fd, strict_library_fd};
        int status = run_final_link(arguments, strict_inputs, 3, snapshots, diagnostics);
        unsigned char *diagnostic_data = NULL;
        size_t diagnostic_size = 0;
        if (status < 0 || !read_file(diagnostics, &diagnostic_data, &diagnostic_size))
            goto cleanup;
        static const char unresolved[] = "undefined dynamic symbol";
        int unresolved_warning = 0;
        for (size_t i = 0; i + sizeof(unresolved) - 1 <= diagnostic_size; ++i)
            if (!memcmp(diagnostic_data + i, unresolved, sizeof(unresolved) - 1)) {
                unresolved_warning = 1;
                break;
            }
        free(diagnostic_data);
        if (!status || unresolved_warning) {
            report_file(diagnostics);
            fputs("could not verify native shared-library dependencies\n", stderr);
            goto cleanup;
        }
        if (!remove_file(probe))
            goto cleanup;
    }
    ok = 1;
cleanup:
    if (!close_fd(&strict_library_fd)) ok = 0;
    if (!close_fd(&strict_fd)) ok = 0;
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
    free(native_inputs);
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
        fputs(soname ? "native shared-library linking failed\n" : "native executable linking failed\n", stderr);
    return ok;
}

int meo_link_linux_native(const char *source, const char *output, FILE *symbol_file,
                          const LinuxNativeSnapshots *snapshots) {
    return link_linux_native(source, output, symbol_file, snapshots, NULL,
                             MEO_BUILD_PROFILE_NORMAL);
}

int meo_link_linux_native_profile(const char *source, const char *output, FILE *symbol_file,
                                  const LinuxNativeSnapshots *snapshots, MeoBuildProfile profile) {
    return link_linux_native(source, output, symbol_file, snapshots, NULL, profile);
}

int meo_link_linux_native_library(const char *source, const char *output, FILE *symbol_file,
                                  const LinuxNativeSnapshots *snapshots, const char *soname) {
    return link_linux_native(source, output, symbol_file, snapshots, soname,
                             MEO_BUILD_PROFILE_NORMAL);
}
