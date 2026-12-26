#ifndef MEO_LSP_SERVER_H
#define MEO_LSP_SERVER_H

#include <stdio.h>

int meo_lsp_server_run(int (*read_input)(char *, int, int), FILE *output);

#endif
