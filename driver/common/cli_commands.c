#include "cli_commands.h"
#include "compiler.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int vo4_cli_valid_project_name(const char *name) {
    return vo4_valid_module_name(name);
}

void vo4_cli_print_help(void) {
    fputs("usage: vo4c <command> [options]\n"
          "       vo4c create cli <name>\n"
          "       vo4c run [--] [program arguments...]\n"
          "       vo4c debug --dap [-- program arguments...]\n"
          "       vo4c build [--debug] [package options]\n"
          "       vo4c update [dependency.path]\n"
          "       vo4c [compiler options] source.vo4 [more.vo4 ...]\n", stdout);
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

char *vo4_cli_template_file(int kind, const char *name) {
    if (!vo4_cli_valid_project_name(name))
        return NULL;
    switch (kind) {
        case VO4_CLI_TEMPLATE_MANIFEST:
            return format_template("[package]\nname = \"%s\"\nkind = \"application\"\n", name);
        case VO4_CLI_TEMPLATE_MAIN:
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
        case VO4_CLI_TEMPLATE_README:
            return format_template(
                "# %s\n\n"
                "This application was created with `vo4c create cli`.\n\n"
                "Run it from this directory:\n\n"
                "```text\n"
                "vo4c run\n"
                "```\n", name);
        case VO4_CLI_TEMPLATE_GITIGNORE:
            return format_template("build/\n", name);
        default:
            return NULL;
    }
}

const char *vo4_cli_template_relative_path(int kind, const char *name,
                                           char *buffer, size_t capacity) {
    static const char *const roots[] = {"vo4.toml", "src/", "README.md", ".gitignore"};
    if (kind < 0 || kind >= VO4_CLI_TEMPLATE_COUNT || !buffer || !capacity)
        return NULL;
    int length = snprintf(buffer, capacity, "%s%s%s", roots[kind],
                          kind == VO4_CLI_TEMPLATE_MAIN ? name : "",
                          kind == VO4_CLI_TEMPLATE_MAIN ? "/main.vo4" : "");
    return length >= 0 && (size_t)length < capacity ? buffer : NULL;
}
