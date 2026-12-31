#define _XOPEN_SOURCE 700
#include "../../common/cli_commands.h"
#include "../../common/package_manifest.h"
#include "project_commands_posix.h"
#include "../../common/package_build_internal.h"
#ifdef __APPLE__
#include "../../toolchain/lldb_macos.h"
#else
#include "../../toolchain/lldb_posix.h"
#endif
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

static char *join_path(const char *a, const char *b) {
    size_t a_len = strlen(a), b_len = strlen(b);
    if (a_len > SIZE_MAX - b_len - 2)
        return NULL;
    char *path = malloc(a_len + b_len + 2);
    if (!path)
        return NULL;
    memcpy(path, a, a_len);
    path[a_len] = '/';
    memcpy(path + a_len + 1, b, b_len + 1);
    return path;
}

static int write_new_file(const char *path, const char *content) {
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0)
        return 0;
    size_t length = strlen(content), offset = 0;
    while (offset < length) {
        ssize_t count = write(fd, content + offset, length - offset);
        if (count < 0) {
            if (errno == EINTR)
                continue;
            close(fd);
            unlink(path);
            return 0;
        }
        offset += (size_t)count;
    }
    if (close(fd)) {
        unlink(path);
        return 0;
    }
    return 1;
}

int meo_posix_probe(const char *path, int search) {
    if (search == 2) {
        char *adapter = NULL;
#ifdef __APPLE__
        int ok = meo_macos_lldb_dap_find(&adapter);
#else
        int ok = meo_posix_lldb_dap_find(&adapter);
#endif
        free(adapter);
        return ok;
    }
    char *root = package_stdlib_path();
    char *leaf = root ? strrchr(root, '/') : NULL;
    if (leaf) *leaf = 0;
    char *file = leaf ? join_path(root, path) : NULL;
    struct stat st;
    int ok = search != 4 && file && stat(file, &st) == 0 && S_ISREG(st.st_mode) &&
             access(file, search ? X_OK : R_OK) == 0;
    free(file);
    free(root);
    if (ok || (search != 1 && search != 4)) return ok;
    const char *name = strrchr(path, '/');
    const char *env = getenv("PATH");
    char *dirs = env ? strdup(env) : NULL, *next = NULL;
    for (char *d = dirs ? strtok_r(dirs, ":", &next) : NULL; d; d = strtok_r(NULL, ":", &next)) {
        file = join_path(d, name ? name + 1 : path);
        ok = file && stat(file, &st) == 0 && S_ISREG(st.st_mode) && access(file, X_OK) == 0;
        free(file);
        if (ok) break;
    }
    free(dirs);
    return ok;
}

int meo_posix_create_command(int argc, char **argv) {
    int library = argc >= 3 ? meo_cli_create_kind(argv[2]) : -1;
    if ((argc == 3 && !strcmp(argv[2], "--help")) ||
        (argc == 4 && (library >= 0) && !strcmp(argv[3], "--help"))) {
        fputs(meo_cli_create_usage(), stdout);
        return 0;
    }
    if (argc != 4 || library < 0 || !meo_cli_valid_project_name(argv[3])) {
        fputs(meo_cli_create_usage(), stderr);
        fputs("  <name> must be a valid Meo module name\n", stderr);
        return 2;
    }
    const char *name = argv[3];
    char *directory = strdup(name);
    char *source = directory ? join_path(directory, "src") : NULL;
    char *module = source ? join_path(source, name) : NULL;
    char *paths[MEO_CLI_TEMPLATE_COUNT] = {0};
    char *contents[MEO_CLI_TEMPLATE_COUNT] = {0};
    int created_directory = 0, created_source = 0, created_module = 0;
    int written[MEO_CLI_TEMPLATE_COUNT] = {0};
    int status = 1;
    if (!directory || !source || !module) {
        fputs("cannot allocate project path\n", stderr);
        goto cleanup;
    }
    if (!mkdir(directory, 0777)) {
        created_directory = 1;
    } else {
        fprintf(stderr, "cannot create project directory '%s': %s\n", directory, strerror(errno));
        goto cleanup;
    }
    if (mkdir(source, 0777)) {
        fprintf(stderr, "cannot create project source directory: %s\n", strerror(errno));
        goto cleanup;
    }
    created_source = 1;
    if (mkdir(module, 0777)) {
        fprintf(stderr, "cannot create project module directory: %s\n", strerror(errno));
        goto cleanup;
    }
    created_module = 1;
    int count = library ? MEO_CLI_TEMPLATE_COUNT : MEO_CLI_EXAMPLE_DIR;
    for (int kind = 0; kind < count; ++kind) {
        if (!meo_cli_directory(kind)) contents[kind] = meo_cli_template_file(kind, name, library);
        char relative[512];
        const char *relative_path = meo_cli_template_relative_path(kind, name, relative, sizeof(relative));
        if ((!meo_cli_directory(kind) && !contents[kind]) || !relative_path) {
            fputs("cannot prepare project template\n", stderr);
            goto cleanup;
        }
        if (kind == MEO_CLI_TEMPLATE_MAIN) {
            char leaf[512];
            if (snprintf(leaf, sizeof(leaf), "%s/main.meo", name) >= (int)sizeof(leaf)) {
                fputs("project name is too long\n", stderr);
                goto cleanup;
            }
            paths[kind] = join_path(module, "main.meo");
        } else {
            paths[kind] = join_path(directory, relative_path);
        }
        if (!paths[kind]) {
            fputs("cannot allocate project file path\n", stderr);
            goto cleanup;
        }
        if (meo_cli_directory(kind)) {
            if (mkdir(paths[kind], 0777)) {
                fputs("cannot create template directory\n", stderr);
                goto cleanup;
            }
            written[kind] = 1;
            continue;
        }
        if (!write_new_file(paths[kind], contents[kind])) {
            fprintf(stderr, "cannot write project file '%s': %s\n", paths[kind], strerror(errno));
            goto cleanup;
        }
        written[kind] = 1;
    }
    printf("Created %s\nNext: cd %s%s && meo %s\n", name, name, library ? "/example" : "", library ? "test" : "run");
    status = 0;
cleanup:
    for (int kind = MEO_CLI_TEMPLATE_COUNT - 1; kind >= 0; --kind) {
        if (status && written[kind]) {
            if (meo_cli_directory(kind)) rmdir(paths[kind]);
            else unlink(paths[kind]);
        }
        free(paths[kind]);
        free(contents[kind]);
    }
    if (status && created_module)
        rmdir(module);
    if (status && created_source)
        rmdir(source);
    if (status && created_directory)
        rmdir(directory);
    free(module);
    free(source);
    free(directory);
    return status;
}

static int read_file(const char *path, char **text, int *length) {
    FILE *file = fopen(path, "rb");
    if (!file)
        return 0;
    if (fseek(file, 0, SEEK_END)) {
        fclose(file);
        return 0;
    }
    long end = ftell(file);
    if (end < 0 || end > INT_MAX || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return 0;
    }
    char *data = malloc((size_t)end + 1);
    if (!data) {
        fclose(file);
        return 0;
    }
    size_t total = 0;
    while (total < (size_t)end) {
        size_t count = fread(data + total, 1, (size_t)end - total, file);
        if (!count) {
            free(data);
            fclose(file);
            return 0;
        }
        total += count;
    }
    if (fclose(file)) {
        free(data);
        return 0;
    }
    data[total] = '\0';
    *text = data;
    *length = (int)total;
    return 1;
}

static char *discover_project_root(const char *start) {
    char *root = strdup(start);
    if (!root)
        return NULL;
    for (;;) {
        char *manifest = join_path(root, "meo.toml");
        if (!manifest) {
            free(root);
            return NULL;
        }
        struct stat info;
        int found = !stat(manifest, &info) && S_ISREG(info.st_mode);
        free(manifest);
        if (found)
            return root;
        size_t length = strlen(root);
        while (length > 1 && root[length - 1] == '/')
            root[--length] = '\0';
        char *slash = strrchr(root, '/');
        if (!slash || slash == root) {
            free(root);
            return NULL;
        }
        *slash = '\0';
    }
}

static int run_usage(void) {
    fputs("usage: meo run [--] [program arguments...]\n", stderr);
    return 2;
}

int meo_posix_run_command(int argc, char **argv, MeoPosixPackageBuild build) {
    if (argc == 3 && !strcmp(argv[2], "--help")) {
        fputs("usage: meo run [--] [program arguments...]\n", stdout);
        return 0;
    }
    int first_argument = argc;
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--")) {
            first_argument = i + 1;
            break;
        }
        return run_usage();
    }
    char *cwd = getcwd(NULL, 0);
    char *root = cwd ? discover_project_root(cwd) : NULL;
    if (!root) {
        fputs("cannot find meo.toml in this directory or its parents\n", stderr);
        free(cwd);
        return 1;
    }
    char *manifest_path = join_path(root, "meo.toml");
    char *manifest_text = NULL;
    int manifest_length = 0;
    MeoManifest manifest = {0};
    char *name = NULL, *executable = NULL;
    int status = 1;
    if (!manifest_path || !read_file(manifest_path, &manifest_text, &manifest_length)) {
        fputs("cannot read project manifest\n", stderr);
        goto cleanup;
    }
    if (!meo_parse_manifest(&manifest, manifest_path, manifest_text, manifest_length)) {
        goto cleanup;
    }
    if (!manifest.kind || strcmp(manifest.kind, "application")) {
        fprintf(stderr, "%s: run requires an application package\n", manifest_path);
        goto cleanup;
    }
    if (!manifest.name || !*manifest.name) {
        fprintf(stderr, "%s: application package has no name\n", manifest_path);
        goto cleanup;
    }
    name = strdup(manifest.name);
    char *build_dir = join_path(root, "build");
    executable = name && build_dir ? join_path(build_dir, name) : NULL;
    free(build_dir);
    if (!executable) {
        fputs("cannot prepare application path\n", stderr);
        goto cleanup;
    }
    if (chdir(root)) {
        fprintf(stderr, "cannot enter project directory: %s\n", strerror(errno));
        goto cleanup;
    }
    status = build();
    if (chdir(cwd)) {
        fprintf(stderr, "cannot restore working directory: %s\n", strerror(errno));
        status = 1;
    }
    if (status)
        goto cleanup;
    struct stat info;
    if (stat(executable, &info) || !S_ISREG(info.st_mode)) {
        fputs("package build did not publish an executable\n", stderr);
        status = 1;
        goto cleanup;
    }
    pid_t child = fork();
    if (child < 0) {
        fprintf(stderr, "cannot start program: %s\n", strerror(errno));
        status = 1;
        goto cleanup;
    }
    if (!child) {
        int count = argc - first_argument;
        char **child_argv = calloc((size_t)count + 2, sizeof(*child_argv));
        if (!child_argv)
            _exit(127);
        child_argv[0] = executable;
        for (int i = 0; i < count; ++i)
            child_argv[i + 1] = argv[first_argument + i];
        execv(executable, child_argv);
        fprintf(stderr, "cannot execute '%s': %s\n", executable, strerror(errno));
        _exit(127);
    }
    int child_status = 0;
    while (waitpid(child, &child_status, 0) < 0) {
        if (errno == EINTR)
            continue;
        fprintf(stderr, "cannot wait for program: %s\n", strerror(errno));
        status = 1;
        goto cleanup;
    }
    if (WIFEXITED(child_status))
        status = WEXITSTATUS(child_status);
    else if (WIFSIGNALED(child_status))
        status = 128 + WTERMSIG(child_status);
    else
        status = 1;
cleanup:
    meo_free_manifest(&manifest);
    free(manifest_text);
    free(manifest_path);
    free(executable);
    free(name);
    free(root);
    free(cwd);
    return status;
}

int meo_posix_package_command(int argc, char **argv) {
    /* Discovery is host mechanism. The shared tool owns all command parsing. */
    char *self = NULL;
#ifdef __APPLE__
    uint32_t size = 0; _NSGetExecutablePath(NULL, &size);
    char *buffer = malloc(size);
    if (buffer && !_NSGetExecutablePath(buffer, &size)) self = realpath(buffer, NULL);
    free(buffer);
#else
    self = realpath("/proc/self/exe", NULL);
#endif
    if (!self) {fputs("cannot locate compiler for shared package tool\n", stderr);return 1;}
    const char *override = getenv("MEO_PACKAGE_TOOL");
    char *tool = NULL;
    if (override && *override) {
        if (*override != '/') {free(self);fputs("MEO_PACKAGE_TOOL must be absolute\n", stderr);return 1;}
        tool = strdup(override);
    } else {
        char *parent = strdup(self), *slash = parent ? strrchr(parent, '/') : NULL;
        if (slash) {*slash = 0;tool = join_path(parent, "meo-package");}
        free(parent);
        if (tool && access(tool, X_OK)) {free(tool);tool = strdup("meo-package");}
    }
    char **arguments = calloc((size_t)argc + 3, sizeof(*arguments));
    if (!tool || !arguments) {free(self);free(tool);free(arguments);return 1;}
    arguments[0] = tool;arguments[1] = "--compiler";arguments[2] = self;
    for (int i = 2; i < argc; ++i) arguments[i+1] = argv[i];
    execvp(tool, arguments);
    fprintf(stderr, "cannot start shared package tool: %s; install meo-package or set MEO_PACKAGE_TOOL\n", strerror(errno));
    free(self);free(tool);free(arguments);return 1;
}
