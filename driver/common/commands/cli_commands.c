#include "cli_commands.h"
#include "compiler.h"
#include "../../../compiler/src/standard_packages.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int meo_cli_create_kind(const char *name) {
    if (!strcmp(name, "cli")) return MEO_CLI_CREATE_APPLICATION;
    if (!strcmp(name, "lib")) return MEO_CLI_CREATE_LIBRARY;
    if (!strcmp(name, "package")) return MEO_CLI_CREATE_PACKAGE;
    return -1;
}

const char *meo_cli_create_usage(void) {
    return "usage: meo create cli <name>\n       meo create lib <name>\n       meo create package <name>\n";
}

int meo_cli_valid_project_name(const char *name) {
    return meo_valid_module_name(name);
}

static const char *const commands[] = {
    "create cli <name>", "create lib <name>", "create package <name>", "run [--] [program arguments...]",
    "package <add|get|upgrade|verify|vendor|gc> [arguments...]",
    "debug --adapter-path", "debug --dap [--test module::test_name | -- program arguments...]",
    "build [--debug] [--locked] [--offline] [--no-weak-sets] [--no-weak-map-keys]",
    "update [dependency.path]", "fmt [--check|--write] file.meo", "check [path]",
    "lsp --stdio", "test [path] [--list] [--json] [--module name | --test module::test_name]",
    "doctor", "help [command]", "--version", "--help", NULL
};

static int help(const char *topic) {
    int found = 0;
    if (!topic) puts("usage: meo <command> [options]");
    for (int i = 0; commands[i]; ++i) {
        size_t n = strcspn(commands[i], " ");
        if (topic && (strlen(topic) != n || strncmp(topic, commands[i], n))) continue;
        printf("%smeo %s\n", topic && !found ? "usage: " : "       ", commands[i]);
        found = 1;
    }
    if (!topic) puts("       meo [compiler options] source.meo [more.meo ...]");
    if (!found) fputs("unknown help topic; use meo --help\n", stderr);
    return found ? 0 : 2;
}

static void version(void) {
    printf("meo development (stdlib revision %d)\n", MEO_STDLIB_REVISION);
}

static int doctor(MeoProbe probe) {
    static const struct { const char *name, *path; int search, required; } checks[] = {
        {"package catalog", "stdlib/providers.toml", 0, 1},
        {"standard packages", "stdlib/.meo-distribution.json", 0, 1},
        {"default bindings", "stdlib/default-bindings.toml", 0, 1},
        {"Clang", "llvm/bin/clang", 1, 1},
#ifndef __APPLE__
        {"LLD", "llvm/bin/ld.lld", 1, 1},
#endif
#ifdef _WIN32
        {"MinGW", "mingw/include/stdio.h", 0, 1},
#endif
        {"debugger", "lldb-dap", 2, 0},
        {"binding tool", "meo-bind", 3, 0},
        {"Git", "git", 4, 0},
        {NULL, NULL, 0, 0}
    };
    version();
    int failed = 0;
    for (int i = 0; checks[i].name; ++i) {
        const char *path = checks[i].path;
        int ok = probe(path, checks[i].search);
#ifdef _WIN32
        /* Older toolchains put the headers under the target triple. */
        if (!ok && !strcmp(path, "mingw/include/stdio.h")) {
            const char *target = "mingw/x86_64-w64-mingw32/include/stdio.h";
            ok = probe(target, 0);
            if (ok) path = target;
        }
#endif
        if (!ok && checks[i].required) failed = 1;
        printf("%s %s (%s)\n", ok ? "OK" : checks[i].required ? "MISSING" : "OPTIONAL",
               checks[i].name, path);
    }
    if (failed) fputs("Restore the matching Meo installation or toolchain.\n", stderr);
    return failed;
}

/* A negative result delegates to the ordinary command dispatcher. */
int meo_cli_info(int argc, const char *first, const char *second, MeoProbe probe) {
    if (argc < 2) return -1;
    if (!strcmp(first, "package")) return -1;
    if (!strcmp(first, "help") || !strcmp(first, "--help") || !strcmp(first, "-h")) {
        if (argc <= 3) return help(argc == 3 ? second : NULL);
    } else if (argc == 3 && (!strcmp(second, "--help") || !strcmp(second, "-h"))) {
        return help(first);
    } else if (!strcmp(first, "--version")) {
        if (argc == 2) { version(); return 0; }
    } else if (!strcmp(first, "doctor")) {
        if (argc == 2) return doctor(probe);
    } else return -1;
    fputs("unexpected arguments; use meo --help\n", stderr);
    return 2;
}

static char *format_template(const char *format, const char *name) {
    int length = snprintf(NULL, 0, format, name, name);
    if (length < 0 || (size_t)length == SIZE_MAX)
        return NULL;
    char *text = malloc((size_t)length + 1);
    if (!text)
        return NULL;
    if (snprintf(text, (size_t)length + 1, format, name, name) != length) {
        free(text);
        return NULL;
    }
    return text;
}

char *meo_cli_template_file(int kind, const char *name, int library) {
    if (!meo_cli_valid_project_name(name))
        return NULL;
    if (library) {
        switch (kind) {
            case MEO_CLI_TEMPLATE_MANIFEST:
                return format_template(library == MEO_CLI_CREATE_PACKAGE
                    ? "[package]\nname = \"%s\"\nkind = \"package\"\n"
                    : "[package]\nname = \"%s\"\nkind = \"library\"\n", name);
            case MEO_CLI_TEMPLATE_MAIN:
                return format_template("module %s;\n\n/// Double a checked integer.\n/// Example: doubleValue(21)\npublic int64 doubleValue(int64 v_value) { return v_value * 2; }\n", name);
            case MEO_CLI_TEMPLATE_README:
                return format_template(library == MEO_CLI_CREATE_PACKAGE
                    ? "# %s\n\nReusable Meo source package; no standalone DLL is produced.\nAdd a path dependency from your application. Run meo test and meo run from example/.\n"
                    : "# %s\n\nNative shared library project (DLL on Windows). Run meo build here, or meo test and meo run from example/.\n", name);
            case MEO_CLI_TEST_FILE:
                return format_template("module %s_test;\nimport %s { doubleValue };\npublic bool test_double() { return doubleValue(21) == 42; }\n", name);
            case MEO_CLI_EXAMPLE_MANIFEST:
                return format_template("[package]\nname = \"%s_example\"\nkind = \"application\"\n\n[dependencies]\n%s = { path = \"..\" }\n", name);
            case MEO_CLI_EXAMPLE_MAIN:
                return format_template("module %s_example;\nimport std.console { print };\nimport %s { doubleValue };\nvoid main() { print(doubleValue(21)); }\n", name);
        }
    }
    switch (kind) {
        case MEO_CLI_TEMPLATE_MANIFEST:
            return format_template("[package]\nname = \"%s\"\nkind = \"application\"\n", name);
        case MEO_CLI_TEMPLATE_MAIN:
            return format_template(
                "module %s;\n\n"
                "import std.console { print };\n"
                "import std.process as process;\n\n"
                "void main() {\n"
                "    try {\n"
                "        string v_name = process.argumentAt(0) ?? \"world\";\n"
                "        print(`Hello, ${v_name}!`);\n"
                "    } catch (process.ProcessError v_error) {\n"
                "        process.setExitCode(1);\n"
                "        print(`argument error: ${v_error.v_operation}: ${v_error.v_code}`);\n"
                "    }\n"
                "}\n", name);
        case MEO_CLI_TEMPLATE_README:
            return format_template(
                "# %s\n\n"
                "This application was created with `meo create cli`.\n\n"
                "Run it from this directory:\n\n"
                "```text\n"
                "meo run\n"
                "```\n", name);
        case MEO_CLI_TEMPLATE_GITIGNORE:
            return format_template("build/\n.meo/\n", name);
        default:
            return NULL;
    }
}

const char *meo_cli_template_relative_path(int kind, const char *name,
                                           char *buffer, size_t capacity) {
    static const char *const paths[] = {
        "meo.toml", "src/%s/main.meo", "README.md", ".gitignore",
        "example", "example/meo.toml", "example/src",
        "example/src/%s_example", "example/src/%s_example/main.meo",
        "example/src/%s_test", "example/src/%s_test/main.meo"
    };
    if (kind < 0 || kind >= MEO_CLI_TEMPLATE_COUNT || !buffer || !capacity) return NULL;
    int length = snprintf(buffer, capacity, paths[kind], name);
    return length >= 0 && (size_t)length < capacity ? buffer : NULL;
}

int meo_cli_directory(int kind) {
    return kind == MEO_CLI_TEST_DIR || kind == MEO_CLI_EXAMPLE_DIR ||
           kind == MEO_CLI_EXAMPLE_SRC || kind == MEO_CLI_EXAMPLE_MODULE;
}
