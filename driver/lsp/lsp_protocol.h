#ifndef MEO_LSP_PROTOCOL_H
#define MEO_LSP_PROTOCOL_H

#include "../common/json.h"
#include <stddef.h>
#include <stdio.h>

typedef struct {
    FILE *input;
    FILE *output;
} MeoLspTransport;

void meo_lsp_transport_init(MeoLspTransport *transport, FILE *input, FILE *output);
/* Returns 1 for a message, 0 for clean EOF, -1 for a framing/read error. */
int meo_lsp_transport_read(MeoLspTransport *transport, char **body, size_t *length);
int meo_lsp_transport_write(MeoLspTransport *transport, const MeoJson *message);

/* JSON-RPC envelope helpers. id may be NULL for notifications. */
MeoJson *meo_lsp_rpc_response(const MeoJson *id, MeoJson *result);
MeoJson *meo_lsp_rpc_error(const MeoJson *id, int code, const char *message);
MeoJson *meo_lsp_rpc_notification(const char *method, MeoJson *params);
int meo_lsp_send(MeoLspTransport *transport, const MeoJson *message);

#endif
