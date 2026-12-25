#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#define _XOPEN_SOURCE 700
#include "../../common/native_internal.h"
#include "native_linux_headers.h"
#include "../../toolchain/clang_linux.h"
#include "../../target/target.h"
#ifdef __APPLE__
#include "../../native/macho64/native_macho_dylib.h"
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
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

static int copy_stream(FILE *input, FILE *output) {
    char buffer[8192];
    size_t count;
    if (fflush(input) || fseek(input, 0, SEEK_SET))
        return 0;
    while ((count = fread(buffer, 1, sizeof(buffer), input)) != 0)
        if (fwrite(buffer, 1, count, output) != count)
            return 0;
    return !ferror(input) && !ferror(output);
}

static int write_headers(FILE *output, const LinuxNativeHeaders *headers) {
    for (size_t i = 0; i < headers->count; ++i) {
        char *path = realpath(headers->headers[i], NULL);
        struct stat info;
        if (!path || stat(path, &info) || !S_ISREG(info.st_mode)) {
            free(path);
            fputs("could not read supplied C header\n", stderr);
            return 0;
        }
        for (const unsigned char *p = (const unsigned char *)path; *p; ++p)
            if (*p < 32 || *p == '"') {
                free(path);
                fputs("unsupported character in C header path\n", stderr);
                return 0;
            }
        int written = fprintf(output, "#include \"%s\"\n", path);
        free(path);
        if (written < 0)
            return 0;
    }
    return !ferror(output);
}

static int write_struct_headers(FILE *output, const void *context) {
    return fputs("#pragma pack(push)\n", output) != EOF &&
           write_headers(output, context) &&
           fputs("#pragma pack(pop)\n", output) != EOF;
}

static int run_compile(const char *source, const char *object, int strict,
                       const char *diagnostics, int *status) {
    MeoLinuxClangToolchain toolchain = meo_linux_clang_toolchain();
    const char *backend = toolchain.executable;
    MeoLinuxClangCommand command = meo_linux_clang_header_command(&toolchain, source, object, strict);
    int captured = -1;
    if (diagnostics) {
        captured = open(diagnostics, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (captured < 0)
            return 0;
    }
    pid_t child = fork();
    if (!child) {
        if ((captured >= 0 && (dup2(captured, STDOUT_FILENO) < 0 || dup2(captured, STDERR_FILENO) < 0)) ||
            setenv("LC_ALL", "C", 1)) {
            fputs("could not prepare C validation process\n", stderr);
            _exit(127);
        }
        execvp(backend, command.arguments);
        fprintf(stderr, "could not start C validation backend '%s': %s\n", backend, strerror(errno));
        _exit(127);
    }
    int close_ok = captured < 0 || !close(captured);
    if (child < 0)
        return 0;
    int result;
    pid_t waited;
    do {
        waited = waitpid(child, &result, 0);
    } while (waited < 0 && errno == EINTR);
    if (!close_ok || waited != child || !WIFEXITED(result))
        return 0;
    *status = WEXITSTATUS(result);
    return 1;
}

static int expected_arity_error(const char *path) {
    FILE *file = fopen(path, "rb");
    char buffer[8192];
    if (!file)
        return 0;
    size_t count = fread(buffer, 1, sizeof(buffer) - 1, file);
    int ok = !ferror(file);
    if (fclose(file))
        ok = 0;
    buffer[count] = 0;
    return ok && strstr(buffer, "too many arguments to function") != NULL;
}

static int inspect_object(const char *path, NativeSymbol *symbols) {
    FILE *file = fopen(path, "rb");
    unsigned char *data = NULL;
    long length;
    int ok = 0;
    if (!file)
        return 0;
    if (!fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 64 &&
        !fseek(file, 0, SEEK_SET) && (data = malloc((size_t)length)) &&
        fread(data, 1, (size_t)length, file) == (size_t)length)
        ok =
#ifdef __APPLE__
#if defined(__aarch64__) || defined(__arm64__)
            native_inspect_macho_header_object(data, (size_t)length, 0x0100000cu, symbols);
#else
            native_inspect_macho_header_object(data, (size_t)length, 0x01000007u, symbols);
#endif
#else
            meo_current_target()->inspect_object(data, (size_t)length, symbols, MEO_OBJECT_HEADER);
#endif
    if (fclose(file))
        ok = 0;
    free(data);
    return ok;
}

static int finish_source(FILE **file) {
    int ok = !ferror(*file);
    if (fclose(*file))
        ok = 0;
    *file = NULL;
    return ok;
}

static int remove_file(const char *path) {
    if (path && unlink(path) && errno != ENOENT) {
        fprintf(stderr, "cannot remove C validation file: %s\n", strerror(errno));
        return 0;
    }
    return 1;
}

int meo_validate_linux_headers(void *context, FILE *generated, FILE *declarations, FILE *symbol_file) {
    const LinuxNativeHeaders *headers = context;
    NativeSymbol *symbols = NULL;
    char *directory = NULL, *source = NULL, *object = NULL, *diagnostics = NULL;
    FILE *file = NULL;
    int status = 1, ok = 0, created = 0, needs_struct_headers = 0;
    if (!native_needs_struct_headers(declarations, &needs_struct_headers)) {
        fputs("could not inspect C struct declarations\n", stderr);
        goto cleanup;
    }
    if (!native_read_symbols(symbol_file, &symbols)) {
        fputs("could not read external declaration metadata\n", stderr);
        goto cleanup;
    }
    if (!symbols && !needs_struct_headers && !headers->count) {
        ok = 1;
        goto cleanup;
    }
    if ((symbols || needs_struct_headers) && !headers->count) {
        fputs("external functions require at least one --c-header\n", stderr);
        goto cleanup;
    }
    if (needs_struct_headers && !native_inject_struct_headers(generated, write_struct_headers, headers)) {
        fputs("could not include C struct headers in generated C\n", stderr);
        goto cleanup;
    }
    const char *temp = getenv("TMPDIR");
    if (!temp || !*temp)
        temp = "/tmp";
    directory = join_path(temp, "meo-native-XXXXXX");
    if (!directory || !mkdtemp(directory)) {
        fputs("could not prepare C header validation directory\n", stderr);
        goto cleanup;
    }
    created = 1;
    source = join_path(directory, "source.c");
    object = join_path(directory, "object.o");
    diagnostics = join_path(directory, "diagnostics");
    if (!source || !object || !diagnostics)
        goto io_error;
    file = fopen(source, "wb");
    if (!file ||
#ifndef __APPLE__
        !meo_write_linux_target_preamble(file) ||
#endif
        fputs("#include <stdint.h>\n#include <stddef.h>\n", file) == EOF ||
        !copy_stream(declarations, file) ||
        !(needs_struct_headers ? write_struct_headers(file, headers) : write_headers(file, headers)) ||
        (needs_struct_headers &&
         (fputs("#define MEO_NATIVE_STRUCT_CHECKS 1\n", file) == EOF ||
          !copy_stream(declarations, file))) || !finish_source(&file))
        goto io_error;
    if (!run_compile(source, object, 1, NULL, &status) || status) {
        fputs("C header signature validation failed\n", stderr);
        goto cleanup;
    }
    if (!symbols) {
        if (needs_struct_headers)
            goto validate_generated;
        ok = 1;
        goto cleanup;
    }
    file = fopen(source, "wb");
    if (!file)
        goto io_error;
    unsigned reference = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++reference)
        if (!strncmp(symbol->name, "__builtin_", 10) &&
            fprintf(file, "#define %s __meo_native_decl_%u\n", symbol->name, reference) < 0)
            goto io_error;
    if (!write_headers(file, headers))
        goto io_error;
    reference = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++reference) {
        char mapped[64];
        const char *name = symbol->name;
        if (!strncmp(name, "__builtin_", 10)) {
            snprintf(mapped, sizeof(mapped), "__meo_native_decl_%u", reference);
            name = mapped;
        }
        fprintf(file, "#ifdef %s\n#error external symbol must not be a macro\n#endif\n"
                      "void *__meo_native_ref_%u = (void *)&%s;\n",
                name, reference, name);
    }
    if (!finish_source(&file))
        goto io_error;
    if (!run_compile(source, object, 1, NULL, &status) || status) {
        fputs("C header declaration validation failed\n", stderr);
        goto cleanup;
    }
    reference = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++reference) {
        char mapped[64];
        NativeSymbol checked = *symbol;
        checked.next = NULL;
        if (!strncmp(symbol->name, "__builtin_", 10)) {
            snprintf(mapped, sizeof(mapped), "__meo_native_decl_%u", reference);
            checked.name = mapped;
        }
        if (!inspect_object(object, &checked)) {
            fputs("C header external linkage validation failed\n", stderr);
            goto cleanup;
        }
    }
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        file = fopen(source, "wb");
        if (!file || !write_headers(file, headers))
            goto io_error;
        fprintf(file, "void __meo_arity_probe(void) { (void)%s(", symbol->name);
        for (unsigned i = 0; i <= symbol->arity; ++i)
            fprintf(file, "%s0", i ? ", " : "");
        fputs("); }\n", file);
        if (!finish_source(&file))
            goto io_error;
        if (!run_compile(source, object, 1, diagnostics, &status)) {
            fputs("could not run C header arity validation\n", stderr);
            goto cleanup;
        }
        if (!status) {
            fprintf(stderr, "C header function '%s' must have a fixed-arity prototype\n", symbol->name);
            goto cleanup;
        }
        if (status != 1 || !expected_arity_error(diagnostics)) {
            fprintf(stderr, "could not validate the C header arity of '%s'\n", symbol->name);
            goto cleanup;
        }
    }
validate_generated:
    file = fopen(source, "wb");
    if (!file || !copy_stream(generated, file) || !finish_source(&file))
        goto io_error;
    if (!run_compile(source, object, 0, NULL, &status) || status) {
        fputs("generated C compile-only validation failed\n", stderr);
        goto cleanup;
    }
    ok = 1;
    goto cleanup;
io_error:
    fputs("could not write C header validation files\n", stderr);
cleanup:
    if (file && fclose(file)) {
        fputs("cannot close C header validation file\n", stderr);
        ok = 0;
    }
    if (created) {
        if (!remove_file(source))
            ok = 0;
        if (!remove_file(object))
            ok = 0;
        if (!remove_file(diagnostics))
            ok = 0;
        if (rmdir(directory)) {
            fprintf(stderr, "cannot remove C validation directory: %s\n", strerror(errno));
            ok = 0;
        }
    }
    free(diagnostics);
    free(object);
    free(source);
    free(directory);
    native_free_symbols(symbols);
    return ok;
}
