#ifndef MEO_DAP_MESSAGE_H
#define MEO_DAP_MESSAGE_H

#include <stddef.h>
#include <stdio.h>

typedef struct {
    char *body;
    size_t length;
} MeoDapMessage;

/* Return 1 for a message, 0 for clean end of input, and -1 for a protocol or
   allocation failure. The caller owns body on success. */
int meo_dap_read_message(FILE *input, MeoDapMessage *message,
                         char *error, size_t error_capacity);
int meo_dap_write_message(FILE *output, const char *body, size_t length);
void meo_dap_message_dispose(MeoDapMessage *message);

#endif
