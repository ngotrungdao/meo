#ifndef MEO_LSP_PROTOCOL_H
#define MEO_LSP_PROTOCOL_H

#include "../common/json.h"
#include <stddef.h>
#include <stdio.h>

typedef struct {
    int (*read_input)(char *, int, int);
    char buffer[16384], line[8193];
    size_t cursor, end, used, length, received;
    int have_length;
    char *body;
    FILE *output;
} MeoLspTransport;

/* 1 frame, 0 EOF, -1 failure, -2 incomplete nonblocking read. */
int meo_lsp_transport_read(MeoLspTransport *transport, char **body, size_t *length, int wait);
int meo_lsp_transport_write(MeoLspTransport *transport, const MeoJson *message);

/* JSON-RPC envelope helpers. id may be NULL for notifications. */
MeoJson *meo_lsp_rpc_response(const MeoJson *id, MeoJson *result);
MeoJson *meo_lsp_rpc_error(const MeoJson *id, int code, const char *message);
MeoJson *meo_lsp_rpc_notification(const char *method, MeoJson *params);
int meo_lsp_send(MeoLspTransport *transport, const MeoJson *message);

#endif
