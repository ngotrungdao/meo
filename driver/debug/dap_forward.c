#include "dap_forward.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *data;
    size_t length, capacity;
} DapBuffer;

typedef struct {
    const char *text;
    size_t length, position;
} DapScan;

typedef struct {
    size_t key_start, key_end, value_start, value_end;
} DapMember;

static void forward_error(char *error, size_t capacity, const char *format, ...) {
    if (!error || !capacity)
        return;
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(error, capacity, format, arguments);
    va_end(arguments);
}

static int buffer_append(DapBuffer *buffer, const char *data, size_t length) {
    if (length > SIZE_MAX - buffer->length - 1)
        return 0;
    size_t needed = buffer->length + length + 1;
    if (needed > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity : 256;
        while (capacity < needed) {
            if (capacity > SIZE_MAX / 2)
                return 0;
            capacity *= 2;
        }
        char *grown = realloc(buffer->data, capacity);
        if (!grown)
            return 0;
        buffer->data = grown;
        buffer->capacity = capacity;
    }
    if (length)
        memcpy(buffer->data + buffer->length, data, length);
    buffer->length += length;
    buffer->data[buffer->length] = '\0';
    return 1;
}

static int buffer_text(DapBuffer *buffer, const char *text) {
    return buffer_append(buffer, text, strlen(text));
}

static int buffer_json_string(DapBuffer *buffer, const char *text) {
    if (!buffer_text(buffer, "\""))
        return 0;
    for (const unsigned char *cursor = (const unsigned char *)text; *cursor; ++cursor) {
        char escaped[8];
        const char *piece = escaped;
        size_t length = 2;
        switch (*cursor) {
            case '"': escaped[0] = '\\'; escaped[1] = '"'; break;
            case '\\': escaped[0] = '\\'; escaped[1] = '\\'; break;
            case '\b': escaped[0] = '\\'; escaped[1] = 'b'; break;
            case '\f': escaped[0] = '\\'; escaped[1] = 'f'; break;
            case '\n': escaped[0] = '\\'; escaped[1] = 'n'; break;
            case '\r': escaped[0] = '\\'; escaped[1] = 'r'; break;
            case '\t': escaped[0] = '\\'; escaped[1] = 't'; break;
            default:
                if (*cursor < 0x20) {
                    snprintf(escaped, sizeof(escaped), "\\u%04x", *cursor);
                    length = strlen(escaped);
                    piece = escaped;
                } else {
                    length = 1;
                    piece = (const char *)cursor;
                }
                break;
        }
        if (!buffer_append(buffer, piece, length))
            return 0;
    }
    return buffer_text(buffer, "\"");
}

static void scan_whitespace(DapScan *scan) {
    while (scan->position < scan->length &&
           (scan->text[scan->position] == ' ' || scan->text[scan->position] == '\n' ||
            scan->text[scan->position] == '\r' || scan->text[scan->position] == '\t'))
        ++scan->position;
}

static int scan_string(DapScan *scan) {
    scan_whitespace(scan);
    if (scan->position >= scan->length || scan->text[scan->position] != '"')
        return 0;
    ++scan->position;
    while (scan->position < scan->length) {
        unsigned char character = (unsigned char)scan->text[scan->position++];
        if (character == '"')
            return 1;
        if (character == '\\') {
            if (scan->position >= scan->length)
                return 0;
            ++scan->position;
        } else if (character < 0x20) {
            return 0;
        }
    }
    return 0;
}

static int scan_value(DapScan *scan, unsigned depth) {
    if (depth > 64)
        return 0;
    scan_whitespace(scan);
    if (scan->position >= scan->length)
        return 0;
    char character = scan->text[scan->position];
    if (character == '"')
        return scan_string(scan);
    if (character == 't' && scan->length - scan->position >= 4 &&
        !memcmp(scan->text + scan->position, "true", 4)) {
        scan->position += 4;
        return 1;
    }
    if (character == 'f' && scan->length - scan->position >= 5 &&
        !memcmp(scan->text + scan->position, "false", 5)) {
        scan->position += 5;
        return 1;
    }
    if (character == 'n' && scan->length - scan->position >= 4 &&
        !memcmp(scan->text + scan->position, "null", 4)) {
        scan->position += 4;
        return 1;
    }
    if (character == '{' || character == '[') {
        char open = character, close = character == '{' ? '}' : ']';
        ++scan->position;
        ++depth;
        scan_whitespace(scan);
        if (scan->position < scan->length && scan->text[scan->position] == close) {
            ++scan->position;
            return 1;
        }
        for (;;) {
            if (open == '{') {
                if (!scan_string(scan))
                    return 0;
                scan_whitespace(scan);
                if (scan->position >= scan->length || scan->text[scan->position] != ':')
                    return 0;
                ++scan->position;
            }
            if (!scan_value(scan, depth))
                return 0;
            scan_whitespace(scan);
            if (scan->position >= scan->length)
                return 0;
            if (scan->text[scan->position] == close) {
                ++scan->position;
                return 1;
            }
            if (scan->text[scan->position] != ',')
                return 0;
            ++scan->position;
            scan_whitespace(scan);
        }
    }
    size_t start = scan->position;
    while (scan->position < scan->length) {
        character = scan->text[scan->position];
        if (character == ',' || character == ']' || character == '}' ||
            character == ' ' || character == '\n' || character == '\r' ||
            character == '\t')
            break;
        ++scan->position;
    }
    return scan->position > start;
}

static int scan_object_members(const char *text, size_t length, size_t open,
                               DapMember **members, size_t *member_count,
                               size_t *after_close) {
    if (open >= length || text[open] != '{')
        return 0;
    DapScan scan = {text, length, open + 1};
    *members = NULL;
    *member_count = 0;
    scan_whitespace(&scan);
    if (scan.position < length && text[scan.position] == '}') {
        *after_close = scan.position + 1;
        return 1;
    }
    for (;;) {
        scan_whitespace(&scan);
        size_t key_start = scan.position;
        if (!scan_string(&scan))
            return 0;
        size_t key_end = scan.position;
        scan_whitespace(&scan);
        if (scan.position >= length || text[scan.position] != ':')
            return 0;
        ++scan.position;
        scan_whitespace(&scan);
        size_t value_start = scan.position;
        if (!scan_value(&scan, 0))
            return 0;
        size_t value_end = scan.position;
        DapMember *grown = realloc(*members, (*member_count + 1) * sizeof(**members));
        if (!grown)
            return 0;
        *members = grown;
        (*members)[(*member_count)++] =
            (DapMember){key_start, key_end, value_start, value_end};
        scan_whitespace(&scan);
        if (scan.position >= length)
            return 0;
        if (text[scan.position] == '}') {
            *after_close = scan.position + 1;
            return 1;
        }
        if (text[scan.position] != ',')
            return 0;
        ++scan.position;
    }
}

static int member_key_is(const char *body, const DapMember *member, const char *key) {
    size_t length = strlen(key);
    return member->key_end - member->key_start == length + 2 &&
           !memcmp(body + member->key_start + 1, key, length);
}

static int member_string_is(const char *body, const DapMember *member, const char *value) {
    size_t length = strlen(value);
    return member->value_end - member->value_start == length + 2 &&
           body[member->value_start] == '"' && body[member->value_end - 1] == '"' &&
           !memcmp(body + member->value_start + 1, value, length);
}

static int override_key(const char *body, const DapMember *member) {
    return member_key_is(body, member, "program") ||
           member_key_is(body, member, "cwd") ||
           member_key_is(body, member, "args") ||
           member_key_is(body, member, "env") ||
           member_key_is(body, member, "environment");
}

static int append_override_field(DapBuffer *buffer, int *first,
                                 const char *key, const char *value) {
    if (!*first && !buffer_text(buffer, ", "))
        return 0;
    *first = 0;
    if (!buffer_text(buffer, "\"") || !buffer_text(buffer, key) ||
        !buffer_text(buffer, "\": ") || !buffer_json_string(buffer, value))
        return 0;
    return 1;
}

int meo_dap_forward_rewrite_launch(const MeoDebugPlan *plan,
                                   const char *body, size_t body_length,
                                   char **rewritten, size_t *rewritten_length,
                                   char *error, size_t error_capacity) {
    if (!plan || !body || !rewritten || !rewritten_length) {
        forward_error(error, error_capacity, "invalid debug forwarding input");
        return -1;
    }
    *rewritten = NULL;
    *rewritten_length = 0;
    DapScan scan = {body, body_length, 0};
    scan_whitespace(&scan);
    DapMember *top = NULL;
    size_t top_count = 0, top_close = 0;
    if (!scan_object_members(body, body_length, scan.position, &top, &top_count, &top_close)) {
        forward_error(error, error_capacity, "invalid DAP JSON request");
        return -1;
    }
    DapMember *command = NULL, *arguments = NULL, *type = NULL;
    for (size_t i = 0; i < top_count; ++i) {
        if (member_key_is(body, &top[i], "type"))
            type = &top[i];
        if (member_key_is(body, &top[i], "command"))
            command = &top[i];
        if (member_key_is(body, &top[i], "arguments"))
            arguments = &top[i];
    }
    if (type && member_string_is(body, type, "request") &&
        command && member_string_is(body, command, "disconnect")) {
        free(top);
        return MEO_DAP_DISCONNECT;
    }
    if (!command || !member_string_is(body, command, "launch")) {
        free(top);
        return 0;
    }
    DapMember *argument_members = NULL;
    size_t argument_count = 0, arguments_close = 0;
    int arguments_object = 0;
    if (arguments && body[arguments->value_start] == '{') {
        arguments_object = scan_object_members(body, body_length, arguments->value_start,
                                               &argument_members, &argument_count,
                                               &arguments_close);
        if (!arguments_object) {
            free(top);
            forward_error(error, error_capacity, "invalid DAP launch arguments");
            return -1;
        }
    }
    DapBuffer object = {0};
    if (!buffer_text(&object, "{")) {
        free(argument_members);
        free(top);
        forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
        return -1;
    }
    int first = 1;
    for (size_t i = 0; i < argument_count; ++i) {
        if (override_key(body, &argument_members[i]))
            continue;
        if (!first && !buffer_text(&object, ", ")) {
            free(object.data);
            free(argument_members);
            free(top);
            forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
            return -1;
        }
        first = 0;
        if (!buffer_append(&object, body + argument_members[i].key_start,
                           argument_members[i].value_end - argument_members[i].key_start)) {
            free(object.data);
            free(argument_members);
            free(top);
            forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
            return -1;
        }
    }
    if (!append_override_field(&object, &first, "program", plan->program) ||
        !append_override_field(&object, &first, "cwd", plan->cwd)) {
        free(object.data);
        free(argument_members);
        free(top);
        forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
        return -1;
    }
    if (!first && !buffer_text(&object, ", ")) {
        free(object.data);
        free(argument_members);
        free(top);
        forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
        return -1;
    }
    if (!buffer_text(&object, "\"args\": [")) {
        free(object.data);
        free(argument_members);
        free(top);
        forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
        return -1;
    }
    for (size_t i = 0; i < plan->program_argument_count; ++i) {
        if (i && !buffer_text(&object, ", ")) {
            free(object.data);
            free(argument_members);
            free(top);
            forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
            return -1;
        }
        if (!buffer_json_string(&object, plan->program_arguments[i])) {
            free(object.data);
            free(argument_members);
            free(top);
            forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
            return -1;
        }
    }
    if (!buffer_text(&object, "]}")) {
        free(object.data);
        free(argument_members);
        free(top);
        forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
        return -1;
    }
    DapBuffer result = {0};
    if (arguments) {
        if (!buffer_append(&result, body, arguments->value_start) ||
            !buffer_append(&result, object.data, object.length) ||
            !buffer_append(&result, body + arguments->value_end,
                           body_length - arguments->value_end)) {
            free(result.data);
            forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
            return -1;
        }
    } else {
        if (!top_close || !buffer_append(&result, body, top_close - 1) ||
            (top_count && !buffer_text(&result, ", ")) ||
            !buffer_text(&result, "\"arguments\": ") ||
            !buffer_append(&result, object.data, object.length) ||
            !buffer_text(&result, "}") ||
            !buffer_append(&result, body + top_close, body_length - top_close)) {
            free(result.data);
            forward_error(error, error_capacity, "out of memory rewriting DAP launch request");
            return -1;
        }
    }
    free(object.data);
    free(argument_members);
    free(top);
    *rewritten = result.data;
    *rewritten_length = result.length;
    return 1;
}
