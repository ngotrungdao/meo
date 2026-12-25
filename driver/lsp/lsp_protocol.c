#include "lsp_protocol.h"
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define MEO_LSP_MAX_HEADER_LINE 8192u
#define MEO_LSP_MAX_MESSAGE (64u * 1024u * 1024u)

void meo_lsp_transport_init(MeoLspTransport *transport, FILE *input, FILE *output) {
    if (transport) {
        transport->input = input;
        transport->output = output;
    }
}

static int read_line(FILE *input, char **line, size_t *length) {
    char *buffer = NULL;
    size_t used = 0, capacity = 0;
    for (;;) {
        int c = fgetc(input);
        if (c == EOF) {
            if (!used && ferror(input))
                return -1;
            if (!used)
                return 0;
            break;
        }
        if (c == '\n')
            break;
        if (used + 1 > MEO_LSP_MAX_HEADER_LINE) {
            free(buffer);
            return -1;
        }
        if (used == capacity) {
            size_t next = capacity ? capacity * 2 : 128;
            if (next > MEO_LSP_MAX_HEADER_LINE)
                next = MEO_LSP_MAX_HEADER_LINE + 1;
            char *grown = realloc(buffer, next);
            if (!grown) {
                free(buffer);
                return -1;
            }
            buffer = grown;
            capacity = next;
        }
        buffer[used++] = (char)c;
    }
    if (!buffer) {
        buffer = malloc(1);
        if (!buffer)
            return -1;
    }
    if (used && buffer[used - 1] == '\r')
        --used;
    buffer[used] = '\0';
    *line = buffer;
    *length = used;
    return 1;
}

static int header_name_matches(const char *line, size_t length, const char *name) {
    size_t name_length = strlen(name);
    if (length < name_length + 1 || line[name_length] != ':')
        return 0;
    for (size_t i = 0; i < name_length; ++i)
        if (tolower((unsigned char)line[i]) != tolower((unsigned char)name[i]))
            return 0;
    return 1;
}

int meo_lsp_transport_read(MeoLspTransport *transport, char **body, size_t *length) {
    if (!transport || !transport->input || !body || !length)
        return -1;
    *body = NULL;
    *length = 0;
    int found_length = 0;
    size_t content_length = 0;
    for (;;) {
        char *line = NULL;
        size_t line_length = 0;
        int read = read_line(transport->input, &line, &line_length);
        if (read <= 0) {
            if (read == 0 && !found_length)
                return 0;
            fputs("meo lsp: malformed or truncated message header\n", stderr);
            return -1;
        }
        if (!line_length) {
            free(line);
            if (!found_length) {
                fputs("meo lsp: message is missing Content-Length\n", stderr);
                return -1;
            }
            break;
        }
        if (header_name_matches(line, line_length, "Content-Length")) {
            const char *value = line + strlen("Content-Length") + 1;
            while (*value == ' ' || *value == '\t')
                ++value;
            if (!*value) {
                free(line);
                fputs("meo lsp: empty Content-Length header\n", stderr);
                return -1;
            }
            errno = 0;
            char *end = NULL;
            unsigned long long parsed = strtoull(value, &end, 10);
            while (end && (*end == ' ' || *end == '\t'))
                ++end;
            if (errno || !end || *end || parsed > MEO_LSP_MAX_MESSAGE) {
                free(line);
                fputs("meo lsp: invalid Content-Length header\n", stderr);
                return -1;
            }
            if (found_length) {
                free(line);
                fputs("meo lsp: duplicate Content-Length header\n", stderr);
                return -1;
            }
            content_length = (size_t)parsed;
            found_length = 1;
        }
        free(line);
    }
    char *message = malloc(content_length + 1);
    if (!message) {
        fputs("meo lsp: out of memory reading message\n", stderr);
        return -1;
    }
    if (content_length &&
        fread(message, 1, content_length, transport->input) != content_length) {
        free(message);
        fputs("meo lsp: truncated message body\n", stderr);
        return -1;
    }
    message[content_length] = '\0';
    *body = message;
    *length = content_length;
    return 1;
}

int meo_lsp_transport_write(MeoLspTransport *transport, const MeoJson *message) {
    if (!transport || !transport->output || !message)
        return 0;
    char *text = NULL;
    size_t length = 0;
    if (!meo_json_serialize(message, &text, &length)) {
        fputs("meo lsp: cannot serialize JSON-RPC message\n", stderr);
        return 0;
    }
    int ok = fprintf(transport->output, "Content-Length: %zu\r\n\r\n", length) >= 0 &&
             (!length || fwrite(text, 1, length, transport->output) == length) &&
             fflush(transport->output) == 0;
    free(text);
    if (!ok)
        fputs("meo lsp: cannot write JSON-RPC message\n", stderr);
    return ok;
}

MeoJson *meo_lsp_rpc_response(const MeoJson *id, MeoJson *result) {
    MeoJson *response = meo_json_new_object();
    if (!response) {
        meo_json_free(result);
        return NULL;
    }
    meo_json_set(response, "jsonrpc", meo_json_new_string("2.0"));
    meo_json_set(response, "id", id ? meo_json_clone(id) : meo_json_new_null());
    meo_json_set(response, "result", result ? result : meo_json_new_null());
    return response;
}

MeoJson *meo_lsp_rpc_error(const MeoJson *id, int code, const char *message) {
    MeoJson *response = meo_json_new_object();
    MeoJson *error = meo_json_new_object();
    if (!response || !error) {
        meo_json_free(response);
        meo_json_free(error);
        return NULL;
    }
    meo_json_set(error, "code", meo_json_new_number_signed(code));
    meo_json_set(error, "message", meo_json_new_string(message ? message : "error"));
    meo_json_set(response, "jsonrpc", meo_json_new_string("2.0"));
    meo_json_set(response, "id", id ? meo_json_clone(id) : meo_json_new_null());
    meo_json_set(response, "error", error);
    return response;
}

MeoJson *meo_lsp_rpc_notification(const char *method, MeoJson *params) {
    MeoJson *message = meo_json_new_object();
    if (!message) {
        meo_json_free(params);
        return NULL;
    }
    meo_json_set(message, "jsonrpc", meo_json_new_string("2.0"));
    meo_json_set(message, "method", meo_json_new_string(method));
    if (params)
        meo_json_set(message, "params", params);
    return message;
}

int meo_lsp_send(MeoLspTransport *transport, const MeoJson *message) {
    return meo_lsp_transport_write(transport, message);
}
