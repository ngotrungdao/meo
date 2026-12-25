#include "dap_message.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define VO4_DAP_MAX_BODY (64u * 1024u * 1024u)
#define VO4_DAP_MAX_HEADER 8192u

static void dap_error(char *error, size_t capacity, const char *format, ...) {
    if (!error || !capacity)
        return;
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(error, capacity, format, arguments);
    va_end(arguments);
}

static int dap_prefix(const char *text, const char *prefix) {
    while (*prefix) {
        if (tolower((unsigned char)*text) != tolower((unsigned char)*prefix))
            return 0;
        ++text;
        ++prefix;
    }
    return 1;
}

int vo4_dap_read_message(FILE *input, Vo4DapMessage *message,
                         char *error, size_t error_capacity) {
    if (error && error_capacity)
        error[0] = '\0';
    if (!input || !message)
        return -1;
    message->body = NULL;
    message->length = 0;
    size_t content_length = 0;
    int have_length = 0;
    char line[1024];
    int saw_header = 0;
    for (;;) {
        if (!fgets(line, (int)sizeof(line), input)) {
            if (feof(input) && !saw_header)
                return 0;
            dap_error(error, error_capacity, "truncated DAP header");
            return -1;
        }
        saw_header = 1;
        size_t length = strlen(line);
        if (!length || length > VO4_DAP_MAX_HEADER)
            return dap_error(error, error_capacity, "DAP header line is too long"), -1;
        if (line[length - 1] != '\n') {
            dap_error(error, error_capacity, "DAP header line is too long");
            return -1;
        }
        while (length && (line[length - 1] == '\n' || line[length - 1] == '\r'))
            line[--length] = '\0';
        if (!length)
            break;
        if (dap_prefix(line, "Content-Length:")) {
            char *number = line + strlen("Content-Length:");
            while (*number == ' ' || *number == '\t')
                ++number;
            char *end = NULL;
            unsigned long long parsed = strtoull(number, &end, 10);
            if (end == number || *end || parsed > VO4_DAP_MAX_BODY) {
                dap_error(error, error_capacity, "invalid DAP Content-Length");
                return -1;
            }
            content_length = (size_t)parsed;
            have_length = 1;
        }
    }
    if (!have_length) {
        dap_error(error, error_capacity, "DAP message has no Content-Length");
        return -1;
    }
    if (!content_length) {
        dap_error(error, error_capacity, "DAP message has an empty body");
        return -1;
    }
    char *body = malloc(content_length + 1);
    if (!body) {
        dap_error(error, error_capacity, "out of memory reading DAP message");
        return -1;
    }
    if (fread(body, 1, content_length, input) != content_length) {
        free(body);
        dap_error(error, error_capacity, "truncated DAP message body");
        return -1;
    }
    body[content_length] = '\0';
    message->body = body;
    message->length = content_length;
    return 1;
}

int vo4_dap_write_message(FILE *output, const char *body, size_t length) {
    if (!output || !body ||
        fprintf(output, "Content-Length: %zu\r\n\r\n", length) < 0 ||
        fwrite(body, 1, length, output) != length || fflush(output))
        return 0;
    return 1;
}

void vo4_dap_message_dispose(Vo4DapMessage *message) {
    if (!message)
        return;
    free(message->body);
    message->body = NULL;
    message->length = 0;
}
