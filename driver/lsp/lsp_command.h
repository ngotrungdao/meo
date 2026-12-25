#ifndef MEO_LSP_COMMAND_H
#define MEO_LSP_COMMAND_H

#ifdef _WIN32
#include <wchar.h>
int meo_lsp_command_wide(int argc, wchar_t **argv);
#else
int meo_lsp_command(int argc, char **argv);
#endif

#endif
