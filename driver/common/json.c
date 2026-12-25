#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "json.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *text;
    size_t length, position;
    char *error;
    size_t error_capacity;
} JsonParser;

static void json_error(JsonParser *parser, const char *format, ...) {
    if (!parser->error || !parser->error_capacity || (parser->error[0] && parser->error[0] != '\0'))
        return;
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(parser->error, parser->error_capacity, format, arguments);
    va_end(arguments);
}

static void skip_space(JsonParser *parser) {
    while (parser->position < parser->length) {
        char c = parser->text[parser->position];
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
            break;
        ++parser->position;
    }
}

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int append_byte(char **buffer, size_t *length, size_t *capacity, char byte) {
    if (*length + 2 > *capacity) {
        size_t next = *capacity ? *capacity * 2 : 32;
        char *grown = realloc(*buffer, next);
        if (!grown)
            return 0;
        *buffer = grown;
        *capacity = next;
    }
    (*buffer)[(*length)++] = byte;
    (*buffer)[*length] = '\0';
    return 1;
}

static int append_utf8(char **buffer, size_t *length, size_t *capacity, unsigned codepoint) {
    if (codepoint <= 0x7f)
        return append_byte(buffer, length, capacity, (char)codepoint);
    unsigned count = codepoint <= 0x7ff ? 2 : codepoint <= 0xffff ? 3 : 4;
    if (codepoint <= 0x7ff) {
        return append_byte(buffer, length, capacity, (char)(0xc0 | (codepoint >> 6))) &&
               append_byte(buffer, length, capacity, (char)(0x80 | (codepoint & 0x3f)));
    }
    if (count == 3) {
        return append_byte(buffer, length, capacity, (char)(0xe0 | (codepoint >> 12))) &&
               append_byte(buffer, length, capacity, (char)(0x80 | ((codepoint >> 6) & 0x3f))) &&
               append_byte(buffer, length, capacity, (char)(0x80 | (codepoint & 0x3f)));
    }
    return append_byte(buffer, length, capacity, (char)(0xf0 | (codepoint >> 18))) &&
           append_byte(buffer, length, capacity, (char)(0x80 | ((codepoint >> 12) & 0x3f))) &&
           append_byte(buffer, length, capacity, (char)(0x80 | ((codepoint >> 6) & 0x3f))) &&
           append_byte(buffer, length, capacity, (char)(0x80 | (codepoint & 0x3f)));
}

static char *parse_string(JsonParser *parser) {
    skip_space(parser);
    if (parser->position >= parser->length || parser->text[parser->position] != '"')
        return NULL;
    ++parser->position;
    char *result = NULL;
    size_t length = 0, capacity = 0;
    if (!append_byte(&result, &length, &capacity, '\0')) {
        free(result);
        return NULL;
    }
    length = 0;
    while (parser->position < parser->length) {
        unsigned char character = (unsigned char)parser->text[parser->position++];
        if (character == '"') {
            result[length] = '\0';
            return result;
        }
        if (character < 0x20) {
            json_error(parser, "control character in JSON string");
            free(result);
            return NULL;
        }
        if (character != '\\') {
            if (!append_byte(&result, &length, &capacity, (char)character)) {
                free(result);
                return NULL;
            }
            continue;
        }
        if (parser->position >= parser->length) {
            json_error(parser, "truncated JSON escape");
            free(result);
            return NULL;
        }
        char escaped = parser->text[parser->position++];
        unsigned codepoint = 0;
        switch (escaped) {
            case '"': codepoint = '"'; break;
            case '\\': codepoint = '\\'; break;
            case '/': codepoint = '/'; break;
            case 'b': codepoint = '\b'; break;
            case 'f': codepoint = '\f'; break;
            case 'n': codepoint = '\n'; break;
            case 'r': codepoint = '\r'; break;
            case 't': codepoint = '\t'; break;
            case 'u': {
                if (parser->length - parser->position < 4) {
                    json_error(parser, "truncated unicode escape");
                    free(result);
                    return NULL;
                }
                unsigned value = 0;
                for (int i = 0; i < 4; ++i) {
                    int digit = hex_value(parser->text[parser->position++]);
                    if (digit < 0) {
                        json_error(parser, "invalid unicode escape");
                        free(result);
                        return NULL;
                    }
                    value = value * 16 + (unsigned)digit;
                }
                if (value >= 0xd800 && value <= 0xdbff && parser->length - parser->position >= 6 &&
                    parser->text[parser->position] == '\\' &&
                    parser->text[parser->position + 1] == 'u') {
                    parser->position += 2;
                    unsigned low = 0;
                    for (int i = 0; i < 4; ++i) {
                        int digit = hex_value(parser->text[parser->position++]);
                        if (digit < 0) {
                            json_error(parser, "invalid unicode escape");
                            free(result);
                            return NULL;
                        }
                        low = low * 16 + (unsigned)digit;
                    }
                    value = 0x10000 + ((value - 0xd800) << 10) + (low - 0xdc00);
                }
                codepoint = value;
                break;
            }
            default:
                json_error(parser, "invalid JSON escape");
                free(result);
                return NULL;
        }
        if (!append_utf8(&result, &length, &capacity, codepoint)) {
            free(result);
            return NULL;
        }
    }
    json_error(parser, "unterminated JSON string");
    free(result);
    return NULL;
}

static MeoJson *parse_value(JsonParser *parser, unsigned depth);

static MeoJson *new_value(MeoJsonKind kind) {
    MeoJson *value = calloc(1, sizeof(*value));
    if (value)
        value->kind = kind;
    return value;
}

static MeoJson *parse_array(JsonParser *parser, unsigned depth) {
    ++parser->position;
    MeoJson *array = new_value(MEO_JSON_ARRAY);
    if (!array) return NULL;
    skip_space(parser);
    if (parser->position < parser->length && parser->text[parser->position] == ']') {
        ++parser->position;
        return array;
    }
    for (;;) {
        MeoJson *item = parse_value(parser, depth + 1);
        if (!item) {
            meo_json_free(array);
            return NULL;
        }
        MeoJson **grown = realloc(array->u.array.items,
                                  (array->u.array.count + 1) * sizeof(*grown));
        if (!grown) {
            meo_json_free(item);
            meo_json_free(array);
            return NULL;
        }
        array->u.array.items = grown;
        array->u.array.items[array->u.array.count++] = item;
        skip_space(parser);
        if (parser->position < parser->length && parser->text[parser->position] == ',') {
            ++parser->position;
            continue;
        }
        if (parser->position < parser->length && parser->text[parser->position] == ']') {
            ++parser->position;
            return array;
        }
        json_error(parser, "expected ',' or ']' in JSON array");
        meo_json_free(array);
        return NULL;
    }
}

static MeoJson *parse_object(JsonParser *parser, unsigned depth) {
    ++parser->position;
    MeoJson *object = new_value(MEO_JSON_OBJECT);
    if (!object) return NULL;
    skip_space(parser);
    if (parser->position < parser->length && parser->text[parser->position] == '}') {
        ++parser->position;
        return object;
    }
    for (;;) {
        char *key = parse_string(parser);
        if (!key) {
            meo_json_free(object);
            return NULL;
        }
        skip_space(parser);
        if (parser->position >= parser->length || parser->text[parser->position] != ':') {
            json_error(parser, "expected ':' in JSON object");
            free(key);
            meo_json_free(object);
            return NULL;
        }
        ++parser->position;
        MeoJson *value = parse_value(parser, depth + 1);
        if (!value) {
            free(key);
            meo_json_free(object);
            return NULL;
        }
        void *grown = realloc(object->u.object.keys,
                              (object->u.object.count + 1) * sizeof(*object->u.object.keys));
        if (!grown) {
            free(key);
            meo_json_free(value);
            meo_json_free(object);
            return NULL;
        }
        object->u.object.keys = grown;
        grown = realloc(object->u.object.values,
                        (object->u.object.count + 1) * sizeof(*object->u.object.values));
        if (!grown) {
            free(key);
            meo_json_free(value);
            meo_json_free(object);
            return NULL;
        }
        object->u.object.values = grown;
        object->u.object.keys[object->u.object.count] = key;
        object->u.object.values[object->u.object.count++] = value;
        skip_space(parser);
        if (parser->position < parser->length && parser->text[parser->position] == ',') {
            ++parser->position;
            continue;
        }
        if (parser->position < parser->length && parser->text[parser->position] == '}') {
            ++parser->position;
            return object;
        }
        json_error(parser, "expected ',' or '}' in JSON object");
        meo_json_free(object);
        return NULL;
    }
}

static MeoJson *parse_value(JsonParser *parser, unsigned depth) {
    if (depth > 100) {
        json_error(parser, "JSON nesting is too deep");
        return NULL;
    }
    skip_space(parser);
    if (parser->position >= parser->length) {
        json_error(parser, "unexpected end of JSON");
        return NULL;
    }
    char c = parser->text[parser->position];
    if (c == '{') return parse_object(parser, depth);
    if (c == '[') return parse_array(parser, depth);
    if (c == '"') {
        MeoJson *value = new_value(MEO_JSON_STRING);
        if (!value) return NULL;
        value->u.text = parse_string(parser);
        if (!value->u.text) {
            free(value);
            return NULL;
        }
        return value;
    }
    if (c == 't' && parser->length - parser->position >= 4 &&
        !memcmp(parser->text + parser->position, "true", 4)) {
        parser->position += 4;
        MeoJson *value = new_value(MEO_JSON_BOOL);
        if (value) value->u.boolean = 1;
        return value;
    }
    if (c == 'f' && parser->length - parser->position >= 5 &&
        !memcmp(parser->text + parser->position, "false", 5)) {
        parser->position += 5;
        return new_value(MEO_JSON_BOOL);
    }
    if (c == 'n' && parser->length - parser->position >= 4 &&
        !memcmp(parser->text + parser->position, "null", 4)) {
        parser->position += 4;
        return new_value(MEO_JSON_NULL);
    }
    size_t start = parser->position;
    if (parser->text[parser->position] == '-')
        ++parser->position;
    while (parser->position < parser->length) {
        c = parser->text[parser->position];
        if ((c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-')
            ++parser->position;
        else
            break;
    }
    if (parser->position == start) {
        json_error(parser, "invalid JSON value");
        return NULL;
    }
    MeoJson *value = new_value(MEO_JSON_NUMBER);
    if (!value) return NULL;
    size_t length = parser->position - start;
    value->u.text = malloc(length + 1);
    if (!value->u.text) {
        free(value);
        return NULL;
    }
    memcpy(value->u.text, parser->text + start, length);
    value->u.text[length] = '\0';
    return value;
}

MeoJson *meo_json_parse(const char *text, size_t length, char *error, size_t error_capacity) {
    if (error && error_capacity)
        error[0] = '\0';
    JsonParser parser = {text, length, 0, error, error_capacity};
    MeoJson *value = parse_value(&parser, 0);
    if (!value)
        return NULL;
    skip_space(&parser);
    if (parser.position != parser.length) {
        json_error(&parser, "trailing JSON data");
        meo_json_free(value);
        return NULL;
    }
    return value;
}

void meo_json_free(MeoJson *value) {
    if (!value) return;
    if (value->kind == MEO_JSON_STRING || value->kind == MEO_JSON_NUMBER)
        free(value->u.text);
    else if (value->kind == MEO_JSON_ARRAY) {
        for (size_t i = 0; i < value->u.array.count; ++i)
            meo_json_free(value->u.array.items[i]);
        free(value->u.array.items);
    } else if (value->kind == MEO_JSON_OBJECT) {
        for (size_t i = 0; i < value->u.object.count; ++i) {
            free(value->u.object.keys[i]);
            meo_json_free(value->u.object.values[i]);
        }
        free(value->u.object.keys);
        free(value->u.object.values);
    }
    free(value);
}

static int serialize_string(const char *text, char **output, size_t *length, size_t *capacity) {
    if (!append_byte(output, length, capacity, '"')) return 0;
    for (const unsigned char *cursor = (const unsigned char *)text; *cursor; ++cursor) {
        char escaped[8];
        const char *piece = escaped;
        size_t count = 2;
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
                    count = strlen(escaped);
                } else {
                    count = 1;
                    piece = (const char *)cursor;
                }
                break;
        }
        for (size_t i = 0; i < count; ++i)
            if (!append_byte(output, length, capacity, piece[i])) return 0;
    }
    return append_byte(output, length, capacity, '"');
}

static int serialize_value(const MeoJson *value, char **output, size_t *length,
                           size_t *capacity) {
    switch (value->kind) {
        case MEO_JSON_NULL:
            for (const char *p = "null"; *p; ++p)
                if (!append_byte(output, length, capacity, *p)) return 0;
            return 1;
        case MEO_JSON_BOOL:
            for (const char *p = value->u.boolean ? "true" : "false"; *p; ++p)
                if (!append_byte(output, length, capacity, *p)) return 0;
            return 1;
        case MEO_JSON_NUMBER:
            for (const char *p = value->u.text; *p; ++p)
                if (!append_byte(output, length, capacity, *p)) return 0;
            return 1;
        case MEO_JSON_STRING:
            return serialize_string(value->u.text, output, length, capacity);
        case MEO_JSON_ARRAY:
            if (!append_byte(output, length, capacity, '[')) return 0;
            for (size_t i = 0; i < value->u.array.count; ++i) {
                if (i && !append_byte(output, length, capacity, ',')) return 0;
                if (!serialize_value(value->u.array.items[i], output, length, capacity)) return 0;
            }
            return append_byte(output, length, capacity, ']');
        case MEO_JSON_OBJECT:
            if (!append_byte(output, length, capacity, '{')) return 0;
            for (size_t i = 0; i < value->u.object.count; ++i) {
                if (i && !append_byte(output, length, capacity, ',')) return 0;
                if (!serialize_string(value->u.object.keys[i], output, length, capacity) ||
                    !append_byte(output, length, capacity, ':') ||
                    !serialize_value(value->u.object.values[i], output, length, capacity))
                    return 0;
            }
            return append_byte(output, length, capacity, '}');
    }
    return 0;
}

int meo_json_serialize(const MeoJson *value, char **text, size_t *length) {
    if (!value || !text || !length)
        return 0;
    char *output = NULL;
    size_t used = 0, capacity = 0;
    if (!serialize_value(value, &output, &used, &capacity)) {
        free(output);
        return 0;
    }
    *text = output;
    *length = used;
    return 1;
}

MeoJson *meo_json_member(const MeoJson *object, const char *key) {
    if (!object || object->kind != MEO_JSON_OBJECT)
        return NULL;
    for (size_t i = 0; i < object->u.object.count; ++i)
        if (!strcmp(object->u.object.keys[i], key))
            return object->u.object.values[i];
    return NULL;
}

int meo_json_set(MeoJson *object, const char *key, MeoJson *value) {
    if (!object || object->kind != MEO_JSON_OBJECT)
        return 0;
    for (size_t i = 0; i < object->u.object.count; ++i)
        if (!strcmp(object->u.object.keys[i], key)) {
            meo_json_free(object->u.object.values[i]);
            object->u.object.values[i] = value;
            return 1;
        }
    char *key_copy = strdup(key);
    if (!key_copy)
        return 0;
    void *keys = realloc(object->u.object.keys,
                         (object->u.object.count + 1) * sizeof(*object->u.object.keys));
    if (!keys) {
        free(key_copy);
        return 0;
    }
    object->u.object.keys = keys;
    void *values = realloc(object->u.object.values,
                           (object->u.object.count + 1) * sizeof(*object->u.object.values));
    if (!values) {
        free(key_copy);
        return 0;
    }
    object->u.object.values = values;
    object->u.object.keys[object->u.object.count] = key_copy;
    object->u.object.values[object->u.object.count++] = value;
    return 1;
}

int meo_json_remove(MeoJson *object, const char *key) {
    if (!object || object->kind != MEO_JSON_OBJECT)
        return 0;
    for (size_t i = 0; i < object->u.object.count; ++i)
        if (!strcmp(object->u.object.keys[i], key)) {
            free(object->u.object.keys[i]);
            meo_json_free(object->u.object.values[i]);
            for (size_t j = i + 1; j < object->u.object.count; ++j) {
                object->u.object.keys[j - 1] = object->u.object.keys[j];
                object->u.object.values[j - 1] = object->u.object.values[j];
            }
            --object->u.object.count;
            return 1;
        }
    return 0;
}

void meo_json_array_remove(MeoJson *array, size_t index) {
    if (!array || array->kind != MEO_JSON_ARRAY || index >= array->u.array.count)
        return;
    meo_json_free(array->u.array.items[index]);
    for (size_t i = index + 1; i < array->u.array.count; ++i)
        array->u.array.items[i - 1] = array->u.array.items[i];
    --array->u.array.count;
}

MeoJson *meo_json_new_string(const char *text) {
    MeoJson *value = new_value(MEO_JSON_STRING);
    if (!value) return NULL;
    value->u.text = strdup(text ? text : "");
    if (!value->u.text) {
        free(value);
        return NULL;
    }
    return value;
}

MeoJson *meo_json_new_number_unsigned(unsigned long long number) {
    MeoJson *value = new_value(MEO_JSON_NUMBER);
    if (!value) return NULL;
    value->u.text = malloc(32);
    if (!value->u.text) {
        free(value);
        return NULL;
    }
    snprintf(value->u.text, 32, "%llu", number);
    return value;
}

MeoJson *meo_json_new_number_signed(long long number) {
    MeoJson *value = new_value(MEO_JSON_NUMBER);
    if (!value) return NULL;
    value->u.text = malloc(32);
    if (!value->u.text) {
        free(value);
        return NULL;
    }
    snprintf(value->u.text, 32, "%lld", number);
    return value;
}

MeoJson *meo_json_new_bool(int boolean) {
    MeoJson *value = new_value(MEO_JSON_BOOL);
    if (value) value->u.boolean = boolean ? 1 : 0;
    return value;
}

MeoJson *meo_json_new_null(void) {
    return new_value(MEO_JSON_NULL);
}

MeoJson *meo_json_new_object(void) {
    return new_value(MEO_JSON_OBJECT);
}

MeoJson *meo_json_new_array(void) {
    return new_value(MEO_JSON_ARRAY);
}

int meo_json_append(MeoJson *array, MeoJson *value) {
    if (!array || array->kind != MEO_JSON_ARRAY || !value)
        return 0;
    void *items = realloc(array->u.array.items,
                          (array->u.array.count + 1) * sizeof(*array->u.array.items));
    if (!items)
        return 0;
    array->u.array.items = items;
    array->u.array.items[array->u.array.count++] = value;
    return 1;
}

MeoJson *meo_json_clone(const MeoJson *value) {
    if (!value) return NULL;
    if (value->kind == MEO_JSON_NULL) return new_value(MEO_JSON_NULL);
    if (value->kind == MEO_JSON_BOOL) return meo_json_new_bool(value->u.boolean);
    if (value->kind == MEO_JSON_STRING) return meo_json_new_string(value->u.text);
    if (value->kind == MEO_JSON_NUMBER) {
        MeoJson *copy = new_value(MEO_JSON_NUMBER);
        if (!copy) return NULL;
        copy->u.text = strdup(value->u.text);
        if (!copy->u.text) {
            free(copy);
            return NULL;
        }
        return copy;
    }
    if (value->kind == MEO_JSON_ARRAY) {
        MeoJson *copy = meo_json_new_array();
        if (!copy) return NULL;
        for (size_t i = 0; i < value->u.array.count; ++i) {
            MeoJson *item = meo_json_clone(value->u.array.items[i]);
            if (!item || !meo_json_append(copy, item)) {
                meo_json_free(item);
                meo_json_free(copy);
                return NULL;
            }
        }
        return copy;
    }
    if (value->kind == MEO_JSON_OBJECT) {
        MeoJson *copy = meo_json_new_object();
        if (!copy) return NULL;
        for (size_t i = 0; i < value->u.object.count; ++i) {
            MeoJson *item = meo_json_clone(value->u.object.values[i]);
            if (!item || !meo_json_set(copy, value->u.object.keys[i], item)) {
                meo_json_free(item);
                meo_json_free(copy);
                return NULL;
            }
        }
        return copy;
    }
    return NULL;
}
