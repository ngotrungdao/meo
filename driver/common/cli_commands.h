#ifndef MEO_CLI_COMMANDS_H
#define MEO_CLI_COMMANDS_H

#include <stddef.h>

/* Shared content for the developer entry commands. Hosts own filesystem and
   process operations; this module owns validation and template text. */
enum {
    MEO_CLI_TEMPLATE_MANIFEST = 0,
    MEO_CLI_TEMPLATE_MAIN,
    MEO_CLI_TEMPLATE_README,
    MEO_CLI_TEMPLATE_GITIGNORE,
    MEO_CLI_TEMPLATE_COUNT
};

int meo_cli_valid_project_name(const char *name);
void meo_cli_print_help(void);
char *meo_cli_template_file(int kind, const char *name);
const char *meo_cli_template_relative_path(int kind, const char *name,
                                           char *buffer, size_t capacity);

#endif
