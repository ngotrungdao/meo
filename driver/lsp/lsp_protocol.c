#include "lsp_protocol.h"
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define MEO_LSP_MAX_HEADER_LINE 8192u
#define MEO_LSP_MAX_MESSAGE (64u * 1024u * 1024u)

static int header_name_matches(const char *line, size_t length, const char *name) {
    size_t name_length = strlen(name);
    if (length < name_length + 1 || line[name_length] != ':')
        return 0;
    for (size_t i = 0; i < name_length; ++i)
        if (tolower((unsigned char)line[i]) != tolower((unsigned char)name[i]))
            return 0;
    return 1;
}

/* Keep partial headers and bodies between polls. Never wait for a
   subsequent frame while a complete request is ready to dispatch. */
int meo_lsp_transport_read(MeoLspTransport *t, char **body, size_t *length, int wait) {
    for (;;) {
        if (t->cursor == t->end) {
            int n = t->read_input(t->buffer, sizeof(t->buffer), wait);
            if (n == -2)
                return -2;
            if (n <= 0)
                return n || t->body || t->used || t->have_length ? -1 : 0;
            t->cursor = 0;
            t->end = (size_t)n;
        }
        if (t->body) {
            size_t n = t->end - t->cursor;
            if (n > t->length - t->received)
                n = t->length - t->received;
            memcpy(t->body + t->received, t->buffer + t->cursor, n);
            t->cursor += n;
            t->received += n;
            if (t->received < t->length)
                continue;
        } else {
            char c = t->buffer[t->cursor++];
            if (c != '\n') {
                if (t->used == MEO_LSP_MAX_HEADER_LINE || !c)
                    return -1;
                t->line[t->used++] = c;
                continue;
            }
            size_t n = t->used;
            t->used = 0;
            if (n && t->line[n - 1] == '\r')
                --n;
            t->line[n] = 0;
            if (n) {
                if (!header_name_matches(t->line, n, "Content-Length"))
                    continue;
                char *value = t->line + sizeof("Content-Length");
                while (*value == ' ' || *value == '\t') ++value;
                if (t->have_length || !isdigit((unsigned char)*value))
                    return -1;
                errno = 0;
                char *end;
                unsigned long long parsed = strtoull(value, &end, 10);
                while (*end == ' ' || *end == '\t') ++end;
                if (errno || *end || parsed > MEO_LSP_MAX_MESSAGE)
                    return -1;
                t->length = (size_t)parsed;
                t->have_length = 1;
                continue;
            }
            if (!t->have_length)
                return -1;
            t->body = malloc(t->length + 1);
            if (!t->body)
                return -1;
            if (t->length)
                continue;
        }
        *length = t->length;
        *body = t->body;
        (*body)[t->length] = 0;
        t->body = NULL;
        t->received = t->length = t->have_length = 0;
        return 1;
    }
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
