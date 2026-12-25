#ifndef VO4_DAP_MESSAGE_H
#define VO4_DAP_MESSAGE_H

#include <stddef.h>
#include <stdio.h>

typedef struct {
    char *body;
    size_t length;
} Vo4DapMessage;

/* Return 1 for a message, 0 for clean end of input, and -1 for a protocol or
   allocation failure. The caller owns body on success. */
int vo4_dap_read_message(FILE *input, Vo4DapMessage *message,
                         char *error, size_t error_capacity);
int vo4_dap_write_message(FILE *output, const char *body, size_t length);
void vo4_dap_message_dispose(Vo4DapMessage *message);

#endif
