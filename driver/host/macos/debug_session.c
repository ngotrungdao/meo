#define _DARWIN_C_SOURCE 1
#define _XOPEN_SOURCE 700
#include "debug_session.h"
#include "../../common/debug_plan.h"
#include "../../common/package_manifest.h"
#include "../../debug/dap_message.h"
#include "../../debug/dap_server.h"
#include "../../debug/debug_view.h"
#include "../../toolchain/lldb_macos.h"
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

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

static int sign_debug_executable(const char *path) {
    static const char plist[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
        "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\"><dict>"
        "<key>com.apple.security.get-task-allow</key><true/>"
        "</dict></plist>\n";
    char entitlements[] = "/tmp/vo4-debug-entitlements-XXXXXX";
    int fd = mkstemp(entitlements);
    if (fd < 0) {
        fprintf(stderr, "vo4c debug: cannot create macOS debug entitlement: %s\n",
                strerror(errno));
        return 0;
    }
    size_t offset = 0;
    int ok = 0;
    while (offset < sizeof(plist) - 1) {
        ssize_t written = write(fd, plist + offset, sizeof(plist) - 1 - offset);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            break;
        offset += (size_t)written;
    }
    if (offset == sizeof(plist) - 1)
        ok = 1;
    if (close(fd))
        ok = 0;
    pid_t child = -1;
    if (ok) {
        child = fork();
        if (!child) {
            execl("/usr/bin/codesign", "codesign", "--force", "--sign", "-",
                  "--entitlements", entitlements, path, (char *)NULL);
            fprintf(stderr, "vo4c debug: cannot start macOS code signing: %s\n", strerror(errno));
            _exit(127);
        }
        if (child > 0) {
            int status = 0;
            pid_t waited;
            do {
                waited = waitpid(child, &status, 0);
            } while (waited < 0 && errno == EINTR);
            ok = waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
        } else {
            ok = 0;
        }
    }
    if (unlink(entitlements) && errno != ENOENT)
        ok = 0;
    if (!ok)
        fputs("vo4c debug: could not ad-hoc sign the macOS debug executable\n", stderr);
    return ok;
}

static char *read_file(const char *path, int *length) {
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    if (fseek(file, 0, SEEK_END)) {
        fclose(file);
        return NULL;
    }
    long end = ftell(file);
    if (end < 0 || end > INT32_MAX || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return NULL;
    }
    char *text = malloc((size_t)end + 1);
    if (!text) {
        fclose(file);
        return NULL;
    }
    size_t got = fread(text, 1, (size_t)end, file);
    if (got != (size_t)end || fclose(file)) {
        free(text);
        return NULL;
    }
    text[got] = '\0';
    *length = (int)got;
    return text;
}

static char *discover_root(const char *start) {
    char *root = strdup(start);
    if (!root)
        return NULL;
    for (;;) {
        char *manifest = join_path(root, "vo4.toml");
        struct stat info;
        int found = manifest && !stat(manifest, &info) && S_ISREG(info.st_mode);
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

static void debug_usage(FILE *stream) {
    fputs("usage: vo4c debug --dap [-- program arguments...]\n", stream);
}

typedef struct {
    FILE *file;
    pthread_mutex_t *lock;
} PosixAdapterWriter;

static int adapter_write(void *data, const char *body, size_t length) {
    PosixAdapterWriter *writer = data;
    pthread_mutex_lock(writer->lock);
    int ok = vo4_dap_write_message(writer->file, body, length);
    pthread_mutex_unlock(writer->lock);
    return ok;
}

typedef struct {
    FILE *to_adapter;
    const Vo4DebugPlan *plan;
    Vo4DebugView *view;
    PosixAdapterWriter *writer;
} PosixDapPump;

static void *dap_pump_thread(void *data) {
    PosixDapPump *pump = data;
    char error[512];
    int ok = vo4_dap_server_pump(stdin, adapter_write, pump->writer,
                                 pump->plan, pump->view,
                                 error, sizeof(error));
    if (!ok)
        fprintf(stderr, "vo4c debug: %s\n", error[0] ? error : "DAP forwarding failed\n");
    fclose(pump->to_adapter);
    return NULL;
}

int vo4_macos_debug_command(int argc, char **argv, Vo4MacDebugBuild build) {
    setenv("VO4_DEBUG_EXCEPTION_MARKER", "1", 1);
    if (argc == 3 && !strcmp(argv[2], "--help")) {
        debug_usage(stdout);
        return 0;
    }
    size_t first_argument = 0;
    if (!vo4_debug_parse_utf8(argc, argv, &first_argument)) {
        debug_usage(stderr);
        return 2;
    }
    char *cwd = getcwd(NULL, 0);
    char *root = cwd ? discover_root(cwd) : NULL;
    if (!root) {
        fputs("vo4c debug: cannot find vo4.toml in this directory or its parents\n", stderr);
        free(cwd);
        return 1;
    }
    char *manifest_path = join_path(root, "vo4.toml");
    int manifest_length = 0;
    char *manifest_text = manifest_path ? read_file(manifest_path, &manifest_length) : NULL;
    Vo4Manifest manifest = {0};
    char *name = NULL, *debug_dir = NULL, *executable = NULL, *map_path = NULL;
    char *adapter = NULL;
    Vo4DebugView *view = NULL;
    int adapter_pid = -1;
    int status = 1;
    if (!manifest_text || !vo4_parse_manifest(&manifest, manifest_path, manifest_text,
                                               manifest_length)) {
        fputs("vo4c debug: cannot read project manifest\n", stderr);
        goto cleanup;
    }
    if (!manifest.kind || strcmp(manifest.kind, "application")) {
        fprintf(stderr, "vo4c debug: %s: debug requires an application package\n",
                manifest_path);
        goto cleanup;
    }
    if (!manifest.name || !*manifest.name) {
        fprintf(stderr, "vo4c debug: %s: application package has no name\n", manifest_path);
        goto cleanup;
    }
    name = strdup(manifest.name);
    char *build_root = join_path(root, "build");
    debug_dir = build_root ? join_path(build_root, "debug") : NULL;
    free(build_root);
    executable = name && debug_dir ? join_path(debug_dir, name) : NULL;
    if (!executable || asprintf(&map_path, "%s.vo4dbg.json", executable) < 0) {
        map_path = NULL;
        fputs("vo4c debug: cannot prepare debug artifact paths\n", stderr);
        goto cleanup;
    }
    if (!vo4_macos_lldb_dap_find(&adapter)) {
        fputs("vo4c debug: LLDB DAP not found; install lldb-dap or set VO4_LLDB_DAP\n", stderr);
        goto cleanup;
    }
    if (chdir(root)) {
        fprintf(stderr, "vo4c debug: cannot enter project directory: %s\n", strerror(errno));
        goto cleanup;
    }
    int build_status = build();
    if (chdir(cwd)) {
        fprintf(stderr, "vo4c debug: cannot restore working directory: %s\n", strerror(errno));
        build_status = 1;
    }
    if (build_status)
        goto cleanup;
    struct stat info;
    if (stat(executable, &info) || !S_ISREG(info.st_mode)) {
        fputs("vo4c debug: debug build did not publish an executable\n", stderr);
        goto cleanup;
    }
    if (stat(map_path, &info) || !S_ISREG(info.st_mode)) {
        fprintf(stderr, "vo4c debug: debug build did not publish a map: %s\n", map_path);
        goto cleanup;
    }
    if (!sign_debug_executable(executable))
        goto cleanup;
    char view_error[512];
    view = vo4_debug_view_create(map_path, view_error, sizeof(view_error));
    if (!view) {
        fprintf(stderr, "vo4c debug: cannot prepare Vo4 debug presentation: %s\n",
                view_error[0] ? view_error : "unknown error");
        goto cleanup;
    }
    Vo4DebugPlan plan = {
        .program = executable,
        .cwd = cwd,
        .program_arguments = (const char *const *)(argv + first_argument),
        .program_argument_count = (size_t)argc - first_argument,
        .adapter = adapter,
    };
    int bridge[2] = {-1, -1}, output_bridge[2] = {-1, -1};
    if (pipe(bridge) || pipe(output_bridge)) {
        fprintf(stderr, "vo4c debug: cannot create adapter pipes: %s\n", strerror(errno));
        if (bridge[0] >= 0) { close(bridge[0]); close(bridge[1]); }
        if (output_bridge[0] >= 0) { close(output_bridge[0]); close(output_bridge[1]); }
        goto cleanup;
    }
    fflush(stdout);
    adapter_pid = fork();
    if (adapter_pid < 0) {
        close(bridge[0]);
        close(bridge[1]);
        close(output_bridge[0]);
        close(output_bridge[1]);
        fputs("vo4c debug: cannot start LLDB DAP\n", stderr);
        goto cleanup;
    }
    if (!adapter_pid) {
        if (dup2(bridge[0], STDIN_FILENO) < 0) {
            fprintf(stderr, "vo4c debug: cannot connect adapter input: %s\n", strerror(errno));
            _exit(127);
        }
        if (dup2(output_bridge[1], STDOUT_FILENO) < 0)
            _exit(127);
        close(bridge[0]);
        close(bridge[1]);
        close(output_bridge[0]);
        close(output_bridge[1]);
        execl(adapter, adapter, "--no-lldbinit", (char *)NULL);
        fprintf(stderr, "vo4c debug: cannot execute LLDB DAP '%s': %s\n", adapter, strerror(errno));
        _exit(127);
    }
    close(bridge[0]);
    close(output_bridge[1]);
    FILE *to_adapter = fdopen(bridge[1], "wb");
    if (!to_adapter) {
        close(bridge[1]);
        close(output_bridge[0]);
        kill(adapter_pid, SIGTERM);
        while (waitpid(adapter_pid, &status, 0) < 0 && errno == EINTR) {}
        adapter_pid = -1;
        fputs("vo4c debug: cannot open adapter request stream\n", stderr);
        goto cleanup;
    }
    pthread_mutex_t adapter_write_lock = PTHREAD_MUTEX_INITIALIZER;
    PosixAdapterWriter adapter_writer = {to_adapter, &adapter_write_lock};
    vo4_debug_view_set_writer(view, adapter_write, &adapter_writer);
    PosixDapPump pump = {to_adapter, &plan, view, &adapter_writer};
    pthread_t pump_thread;
    int thread_started = pthread_create(&pump_thread, NULL, dap_pump_thread, &pump) == 0;
    if (!thread_started) {
        fclose(to_adapter);
        close(output_bridge[0]);
        kill(adapter_pid, SIGTERM);
        while (waitpid(adapter_pid, &status, 0) < 0 && errno == EINTR) {}
        adapter_pid = -1;
        fputs("vo4c debug: cannot start DAP request forwarding\n", stderr);
        goto cleanup;
    }
    FILE *from_adapter = fdopen(output_bridge[0], "rb");
    if (!from_adapter) {
        fputs("vo4c debug: cannot open adapter output stream\n", stderr);
        kill(adapter_pid, SIGTERM);
        goto cleanup;
    }
    int adapter_pipe_ok = 1;
    for (;;) {
        Vo4DapMessage message = {0};
        char error[512];
        int read = vo4_dap_read_message(from_adapter, &message, error, sizeof(error));
        if (!read) {
            adapter_pipe_ok = !ferror(from_adapter) && !error[0];
            break;
        }
        if (read < 0) {
            fprintf(stderr, "vo4c debug: invalid DAP response from adapter: %s\n", error);
            adapter_pipe_ok = 0;
            break;
        }
        char *translated = NULL;
        size_t translated_length = 0;
        int changed = vo4_debug_view_translate(view, message.body, message.length,
                                               &translated, &translated_length,
                                               error, sizeof(error));
        if (changed == 2) {
            vo4_dap_message_dispose(&message);
            continue;
        }
        if (changed < 0) {
            fprintf(stderr, "vo4c debug: cannot present debugger response: %s\n", error);
            vo4_dap_message_dispose(&message);
            adapter_pipe_ok = 0;
            break;
        }
        const char *outgoing = changed ? translated : message.body;
        size_t outgoing_length = changed ? translated_length : message.length;
        int written = vo4_dap_write_message(stdout, outgoing, outgoing_length);
        free(translated);
        vo4_dap_message_dispose(&message);
        if (!written) {
            fputs("vo4c debug: cannot write DAP response\n", stderr);
            adapter_pipe_ok = 0;
            break;
        }
    }
    fclose(from_adapter);
    int adapter_status = 0;
    if (!adapter_pipe_ok)
        kill(adapter_pid, SIGTERM);
    while (waitpid(adapter_pid, &adapter_status, 0) < 0) {
        if (errno == EINTR)
            continue;
        break;
    }
    adapter_pid = -1;
    pthread_cancel(pump_thread);
    if (WIFEXITED(adapter_status))
        status = WEXITSTATUS(adapter_status);
    else if (WIFSIGNALED(adapter_status))
        status = 128 + WTERMSIG(adapter_status);
    else
        status = 1;
cleanup:
    if (adapter_pid > 0) {
        kill(adapter_pid, SIGTERM);
        while (waitpid(adapter_pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    vo4_free_manifest(&manifest);
    vo4_debug_view_destroy(view);
    free(adapter);
    free(map_path);
    free(executable);
    free(debug_dir);
    free(name);
    free(manifest_text);
    free(manifest_path);
    free(root);
    free(cwd);
    return status;
}
