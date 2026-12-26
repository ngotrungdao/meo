#include "cli_commands.h"
#include "compiler.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int meo_cli_valid_project_name(const char *name) {
    return meo_valid_module_name(name);
}

void meo_cli_print_help(void) {
    fputs("usage: meo <command> [options]\n"
          "       meo create cli <name>\n"
          "       meo run [--] [program arguments...]\n"
          "       meo debug --adapter-path\n"
          "       meo debug --dap [--test module::test_name | -- program arguments...]\n"
          "       meo build [--debug] [package options]\n"
          "       meo update [dependency.path]\n"
          "       meo fmt [--check|--write] file.meo\n"
          "       meo check [path]\n"
          "       meo lsp --stdio\n"
          "       meo test [path] [--list] [--json] [--module name | --test module::test_name]\n"
          "       meo [compiler options] source.meo [more.meo ...]\n", stdout);
}

static char *format_template(const char *format, const char *name) {
    int length = snprintf(NULL, 0, format, name);
    if (length < 0 || (size_t)length == SIZE_MAX)
        return NULL;
    char *text = malloc((size_t)length + 1);
    if (!text)
        return NULL;
    if (snprintf(text, (size_t)length + 1, format, name) != length) {
        free(text);
        return NULL;
    }
    return text;
}

char *meo_cli_template_file(int kind, const char *name) {
    if (!meo_cli_valid_project_name(name))
        return NULL;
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
            return format_template("build/\n", name);
        default:
            return NULL;
    }
}

const char *meo_cli_template_relative_path(int kind, const char *name,
                                           char *buffer, size_t capacity) {
    static const char *const roots[] = {"meo.toml", "src/", "README.md", ".gitignore"};
    if (kind < 0 || kind >= MEO_CLI_TEMPLATE_COUNT || !buffer || !capacity)
        return NULL;
    int length = snprintf(buffer, capacity, "%s%s%s", roots[kind],
                          kind == MEO_CLI_TEMPLATE_MAIN ? name : "",
                          kind == MEO_CLI_TEMPLATE_MAIN ? "/main.meo" : "");
    return length >= 0 && (size_t)length < capacity ? buffer : NULL;
}
