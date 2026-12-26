#include "debug_map.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MEO_DEBUG_JSON_MAX_BYTES (64u * 1024u * 1024u)
#define MEO_DEBUG_JSON_MAX_DEPTH 64u

typedef enum { JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } JsonKind;
typedef struct JsonValue JsonValue;
typedef struct {
    char *key;
    JsonValue *value;
} JsonMember;
struct JsonValue {
    JsonKind kind;
    union {
        int boolean;
        uint64_t number;
        char *string;
        struct {
            JsonValue **items;
            size_t count;
        } array;
        struct {
            JsonMember *members;
            size_t count;
        } object;
    } value;
};

typedef struct {
    const char *text;
    size_t length, offset;
    char *error;
    size_t error_capacity;
    int failed;
} JsonParser;

static void parser_error(JsonParser *parser, const char *format, ...) {
    if (parser->failed)
        return;
    parser->failed = 1;
    if (!parser->error || !parser->error_capacity)
        return;
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(parser->error, parser->error_capacity, format, arguments);
    va_end(arguments);
}

static void skip_space(JsonParser *parser) {
    while (parser->offset < parser->length) {
        char character = parser->text[parser->offset];
        if (character != ' ' && character != '\n' && character != '\r' && character != '\t')
            break;
        ++parser->offset;
    }
}

static int consume(JsonParser *parser, char expected) {
    skip_space(parser);
    if (parser->offset >= parser->length || parser->text[parser->offset] != expected) {
        parser_error(parser, "expected '%c' at byte %zu", expected, parser->offset);
        return 0;
    }
    ++parser->offset;
    return 1;
}

static int hexadecimal(char character) {
    if (character >= '0' && character <= '9')
        return character - '0';
    if (character >= 'a' && character <= 'f')
        return character - 'a' + 10;
    if (character >= 'A' && character <= 'F')
        return character - 'A' + 10;
    return -1;
}

static int append_utf8(char *output, size_t *used, size_t capacity, uint32_t codepoint) {
    size_t needed = codepoint <= 0x7f ? 1 : codepoint <= 0x7ff ? 2 :
                    codepoint <= 0xffff ? 3 : 4;
    if (*used > capacity - needed)
        return 0;
    if (needed == 1)
        output[(*used)++] = (char)codepoint;
    else if (needed == 2) {
        output[(*used)++] = (char)(0xc0 | (codepoint >> 6));
        output[(*used)++] = (char)(0x80 | (codepoint & 0x3f));
    } else if (needed == 3) {
        output[(*used)++] = (char)(0xe0 | (codepoint >> 12));
        output[(*used)++] = (char)(0x80 | ((codepoint >> 6) & 0x3f));
        output[(*used)++] = (char)(0x80 | (codepoint & 0x3f));
    } else {
        output[(*used)++] = (char)(0xf0 | (codepoint >> 18));
        output[(*used)++] = (char)(0x80 | ((codepoint >> 12) & 0x3f));
        output[(*used)++] = (char)(0x80 | ((codepoint >> 6) & 0x3f));
        output[(*used)++] = (char)(0x80 | (codepoint & 0x3f));
    }
    return 1;
}

static int parse_hex4(JsonParser *parser, uint32_t *value) {
    if (parser->length - parser->offset < 4) {
        parser_error(parser, "truncated unicode escape");
        return 0;
    }
    uint32_t result = 0;
    for (int i = 0; i < 4; ++i) {
        int digit = hexadecimal(parser->text[parser->offset++]);
        if (digit < 0) {
            parser_error(parser, "invalid unicode escape");
            return 0;
        }
        result = result * 16 + (uint32_t)digit;
    }
    *value = result;
    return 1;
}

static char *parse_string(JsonParser *parser) {
    skip_space(parser);
    if (parser->offset >= parser->length || parser->text[parser->offset] != '"') {
        parser_error(parser, "expected string at byte %zu", parser->offset);
        return NULL;
    }
    ++parser->offset;
    size_t capacity = parser->length - parser->offset + 1;
    char *result = malloc(capacity);
    if (!result) {
        parser_error(parser, "out of memory while parsing JSON string");
        return NULL;
    }
    size_t used = 0;
    while (parser->offset < parser->length) {
        unsigned char character = (unsigned char)parser->text[parser->offset++];
        if (character == '"') {
            result[used] = '\0';
            return result;
        }
        if (character < 0x20) {
            parser_error(parser, "unescaped control character in JSON string");
            break;
        }
        if (character != '\\') {
            if (used >= capacity - 1) {
                parser_error(parser, "JSON string expansion exceeded input length");
                break;
            }
            result[used++] = (char)character;
            continue;
        }
        if (parser->offset >= parser->length) {
            parser_error(parser, "truncated JSON string escape");
            break;
        }
        char escaped = parser->text[parser->offset++];
        uint32_t codepoint = 0;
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
                if (!parse_hex4(parser, &codepoint))
                    goto fail;
                if (codepoint >= 0xd800 && codepoint <= 0xdbff) {
                    if (parser->offset > parser->length - 2 ||
                        parser->text[parser->offset] != '\\' ||
                        parser->text[parser->offset + 1] != 'u') {
                        parser_error(parser, "missing low surrogate in JSON string");
                        goto fail;
                    }
                    parser->offset += 2;
                    uint32_t low;
                    if (!parse_hex4(parser, &low) || low < 0xdc00 || low > 0xdfff) {
                        parser_error(parser, "invalid low surrogate in JSON string");
                        goto fail;
                    }
                    codepoint = 0x10000u + ((codepoint - 0xd800u) << 10) + (low - 0xdc00u);
                } else if (codepoint >= 0xdc00 && codepoint <= 0xdfff) {
                    parser_error(parser, "unexpected low surrogate in JSON string");
                    goto fail;
                }
                break;
            }
            default:
                parser_error(parser, "invalid JSON escape");
                goto fail;
        }
        if (!append_utf8(result, &used, capacity - 1, codepoint)) {
            parser_error(parser, "JSON string expansion exceeded input length");
            goto fail;
        }
        if (codepoint == 0) {
            parser_error(parser, "NUL is not representable in a debug map string");
            goto fail;
        }
    }
    parser_error(parser, "unterminated JSON string");
fail:
    free(result);
    return NULL;
}

static JsonValue *parse_value(JsonParser *parser, unsigned depth);

static JsonValue *new_value(JsonParser *parser, JsonKind kind) {
    JsonValue *value = calloc(1, sizeof(*value));
    if (!value)
        parser_error(parser, "out of memory while parsing JSON");
    else
        value->kind = kind;
    return value;
}

static void free_json(JsonValue *value) {
    if (!value)
        return;
    if (value->kind == JSON_STRING)
        free(value->value.string);
    else if (value->kind == JSON_ARRAY) {
        for (size_t i = 0; i < value->value.array.count; ++i)
            free_json(value->value.array.items[i]);
        free(value->value.array.items);
    } else if (value->kind == JSON_OBJECT) {
        for (size_t i = 0; i < value->value.object.count; ++i) {
            free(value->value.object.members[i].key);
            free_json(value->value.object.members[i].value);
        }
        free(value->value.object.members);
    }
    free(value);
}

static JsonValue *parse_number(JsonParser *parser) {
    skip_space(parser);
    if (parser->offset >= parser->length ||
        parser->text[parser->offset] < '0' || parser->text[parser->offset] > '9') {
        parser_error(parser, "expected non-negative integer at byte %zu", parser->offset);
        return NULL;
    }
    uint64_t number = 0;
    size_t start = parser->offset;
    while (parser->offset < parser->length &&
           parser->text[parser->offset] >= '0' && parser->text[parser->offset] <= '9') {
        unsigned digit = (unsigned)(parser->text[parser->offset++] - '0');
        if (number > (UINT64_MAX - digit) / 10) {
            parser_error(parser, "integer overflow in JSON number at byte %zu", start);
            return NULL;
        }
        number = number * 10 + digit;
    }
    if (parser->offset < parser->length) {
        char next = parser->text[parser->offset];
        if (next == '.' || next == 'e' || next == 'E') {
            parser_error(parser, "fractional/exponent numbers are not part of this schema");
            return NULL;
        }
    }
    JsonValue *value = new_value(parser, JSON_NUMBER);
    if (value)
        value->value.number = number;
    return value;
}

static JsonValue *parse_array(JsonParser *parser, unsigned depth) {
    JsonValue *result = new_value(parser, JSON_ARRAY);
    if (!result)
        return NULL;
    ++parser->offset;
    skip_space(parser);
    if (parser->offset < parser->length && parser->text[parser->offset] == ']') {
        ++parser->offset;
        return result;
    }
    for (;;) {
        JsonValue *item = parse_value(parser, depth + 1);
        if (!item)
            goto fail;
        if (result->value.array.count == SIZE_MAX / sizeof(*result->value.array.items)) {
            parser_error(parser, "JSON array is too large");
            free_json(item);
            goto fail;
        }
        JsonValue **grown = realloc(result->value.array.items,
                                    (result->value.array.count + 1) * sizeof(*grown));
        if (!grown) {
            parser_error(parser, "out of memory while parsing JSON array");
            free_json(item);
            goto fail;
        }
        result->value.array.items = grown;
        result->value.array.items[result->value.array.count++] = item;
        skip_space(parser);
        if (parser->offset < parser->length && parser->text[parser->offset] == ',') {
            ++parser->offset;
            continue;
        }
        if (parser->offset < parser->length && parser->text[parser->offset] == ']') {
            ++parser->offset;
            return result;
        }
        parser_error(parser, "expected ',' or ']' at byte %zu", parser->offset);
        goto fail;
    }
fail:
    free_json(result);
    return NULL;
}

static JsonValue *parse_object(JsonParser *parser, unsigned depth) {
    JsonValue *result = new_value(parser, JSON_OBJECT);
    if (!result)
        return NULL;
    ++parser->offset;
    skip_space(parser);
    if (parser->offset < parser->length && parser->text[parser->offset] == '}') {
        ++parser->offset;
        return result;
    }
    for (;;) {
        char *key = parse_string(parser);
        if (!key)
            goto fail;
        for (size_t i = 0; i < result->value.object.count; ++i)
            if (!strcmp(result->value.object.members[i].key, key)) {
                parser_error(parser, "duplicate JSON object key '%s'", key);
                free(key);
                goto fail;
            }
        if (!consume(parser, ':')) {
            free(key);
            goto fail;
        }
        JsonValue *item = parse_value(parser, depth + 1);
        if (!item) {
            free(key);
            goto fail;
        }
        if (result->value.object.count == SIZE_MAX / sizeof(*result->value.object.members)) {
            parser_error(parser, "JSON object is too large");
            free(key);
            free_json(item);
            goto fail;
        }
        JsonMember *grown = realloc(result->value.object.members,
                                    (result->value.object.count + 1) * sizeof(*grown));
        if (!grown) {
            parser_error(parser, "out of memory while parsing JSON object");
            free(key);
            free_json(item);
            goto fail;
        }
        result->value.object.members = grown;
        result->value.object.members[result->value.object.count++] =
            (JsonMember){key, item};
        skip_space(parser);
        if (parser->offset < parser->length && parser->text[parser->offset] == ',') {
            ++parser->offset;
            continue;
        }
        if (parser->offset < parser->length && parser->text[parser->offset] == '}') {
            ++parser->offset;
            return result;
        }
        parser_error(parser, "expected ',' or '}' at byte %zu", parser->offset);
        goto fail;
    }
fail:
    free_json(result);
    return NULL;
}

static JsonValue *parse_value(JsonParser *parser, unsigned depth) {
    if (depth > MEO_DEBUG_JSON_MAX_DEPTH) {
        parser_error(parser, "JSON nesting is too deep");
        return NULL;
    }
    skip_space(parser);
    if (parser->offset >= parser->length) {
        parser_error(parser, "unexpected end of JSON");
        return NULL;
    }
    char character = parser->text[parser->offset];
    if (character == '{')
        return parse_object(parser, depth);
    if (character == '[')
        return parse_array(parser, depth);
    if (character == '"') {
        JsonValue *value = new_value(parser, JSON_STRING);
        if (!value)
            return NULL;
        value->value.string = parse_string(parser);
        if (!value->value.string) {
            free(value);
            return NULL;
        }
        return value;
    }
    if (character >= '0' && character <= '9')
        return parse_number(parser);
    if (parser->length - parser->offset >= 4 && !memcmp(parser->text + parser->offset, "true", 4)) {
        parser->offset += 4;
        JsonValue *value = new_value(parser, JSON_BOOL);
        if (value)
            value->value.boolean = 1;
        return value;
    }
    if (parser->length - parser->offset >= 5 && !memcmp(parser->text + parser->offset, "false", 5)) {
        parser->offset += 5;
        JsonValue *value = new_value(parser, JSON_BOOL);
        return value;
    }
    if (parser->length - parser->offset >= 4 && !memcmp(parser->text + parser->offset, "null", 4)) {
        parser->offset += 4;
        return new_value(parser, JSON_NULL);
    }
    parser_error(parser, "invalid JSON value at byte %zu", parser->offset);
    return NULL;
}

static JsonValue *member(const JsonValue *object, const char *key) {
    if (!object || object->kind != JSON_OBJECT)
        return NULL;
    for (size_t i = 0; i < object->value.object.count; ++i)
        if (!strcmp(object->value.object.members[i].key, key))
            return object->value.object.members[i].value;
    return NULL;
}

static int field_string(JsonParser *parser, const JsonValue *object, const char *key,
                        const char **result) {
    JsonValue *value = member(object, key);
    if (!value || value->kind != JSON_STRING) {
        parser_error(parser, "debug map field '%s' must be a string", key);
        return 0;
    }
    *result = value->value.string;
    return 1;
}

static int field_number(JsonParser *parser, const JsonValue *object, const char *key,
                        uint64_t *result) {
    JsonValue *value = member(object, key);
    if (!value || value->kind != JSON_NUMBER) {
        parser_error(parser, "debug map field '%s' must be an unsigned integer", key);
        return 0;
    }
    *result = value->value.number;
    return 1;
}

static int field_bool(JsonParser *parser, const JsonValue *object, const char *key,
                      int *result) {
    JsonValue *value = member(object, key);
    if (!value || value->kind != JSON_BOOL) {
        parser_error(parser, "debug map field '%s' must be a boolean", key);
        return 0;
    }
    *result = value->value.boolean;
    return 1;
}

static int field_id(JsonParser *parser, const JsonValue *object, const char *key, size_t expected) {
    uint64_t id;
    if (!field_number(parser, object, key, &id))
        return 0;
    if (id != expected) {
        parser_error(parser, "debug map field '%s' id %llu is out of sequence (expected %zu)",
                     key, (unsigned long long)id, expected);
        return 0;
    }
    return 1;
}

static int number_id(JsonParser *parser, const JsonValue *object, const char *key,
                     uint32_t limit, uint32_t *result) {
    uint64_t value;
    if (!field_number(parser, object, key, &value))
        return 0;
    if (value >= limit || value > UINT32_MAX) {
        parser_error(parser, "debug map field '%s' references an absent record", key);
        return 0;
    }
    *result = (uint32_t)value;
    return 1;
}

static int parse_sources(JsonParser *parser, const JsonValue *root, MeoDebugMap *map) {
    JsonValue *items = member(root, "sources");
    if (!items || items->kind != JSON_ARRAY) {
        parser_error(parser, "debug map field 'sources' must be an array");
        return 0;
    }
    for (size_t i = 0; i < items->value.array.count; ++i) {
        JsonValue *item = items->value.array.items[i];
        if (item->kind != JSON_OBJECT || !field_id(parser, item, "id", i))
            return 0;
        const char *path, *encoding;
        if (!field_string(parser, item, "path", &path) ||
            !field_string(parser, item, "encoding", &encoding))
            return 0;
        uint64_t stamp;
        if (meo_debug_map_add_source(map, path, encoding) == MEO_DEBUG_MAP_NO_ID ||
            (member(item, "stamp") && (!field_number(parser, item, "stamp", &stamp) ||
                                       !meo_map_stamp_source(map, i, stamp)))) {
            parser_error(parser, "invalid source record %zu", i);
            return 0;
        }
    }
    return 1;
}

static int parse_functions(JsonParser *parser, const JsonValue *root, MeoDebugMap *map) {
    JsonValue *items = member(root, "functions");
    if (!items || items->kind != JSON_ARRAY) {
        parser_error(parser, "debug map field 'functions' must be an array");
        return 0;
    }
    for (size_t i = 0; i < items->value.array.count; ++i) {
        JsonValue *item = items->value.array.items[i];
        if (item->kind != JSON_OBJECT || !field_id(parser, item, "id", i))
            return 0;
        MeoDebugFunction function = {0};
        if (!field_string(parser, item, "name", &function.name) ||
            !field_string(parser, item, "qualified_name", &function.qualified_name) ||
            !field_string(parser, item, "c_symbol", &function.c_symbol) ||
            !number_id(parser, item, "source_id", (uint32_t)meo_debug_map_source_count(map),
                       &function.source_id) ||
            !field_bool(parser, item, "synthetic", &function.synthetic))
            return 0;
        uint64_t number;
        if (!field_number(parser, item, "begin", &number))
            return 0;
        function.begin = number;
        if (!field_number(parser, item, "end", &number))
            return 0;
        function.end = number;
        JsonValue *generic = member(item, "generic");
        if (!generic) {
            parser_error(parser, "debug map function field 'generic' is missing");
            return 0;
        }
        if (generic->kind != JSON_NULL) {
            if (generic->kind != JSON_OBJECT)
                return parser_error(parser, "debug map function generic must be null or object"), 0;
            if (!field_string(parser, generic, "origin", &function.generic_origin))
                return 0;
            uint64_t specialization;
            if (!field_number(parser, generic, "specialization_id", &specialization) ||
                specialization > UINT32_MAX) {
                parser_error(parser, "invalid specialization_id");
                return 0;
            }
            function.specialization_id = (uint32_t)specialization;
            JsonValue *arguments = member(generic, "arguments");
            if (!arguments || arguments->kind != JSON_ARRAY) {
                parser_error(parser, "debug map generic arguments must be an array");
                return 0;
            }
            if (arguments->value.array.count) {
                const char **names = malloc(arguments->value.array.count * sizeof(*names));
                if (!names) {
                    parser_error(parser, "out of memory for debug map generic arguments");
                    return 0;
                }
                for (size_t j = 0; j < arguments->value.array.count; ++j) {
                    JsonValue *argument = arguments->value.array.items[j];
                    if (argument->kind != JSON_STRING) {
                        free(names);
                        parser_error(parser, "debug map generic argument must be a string");
                        return 0;
                    }
                    names[j] = argument->value.string;
                }
                function.generic_argument_count = arguments->value.array.count;
                function.generic_arguments = names;
                uint32_t id = meo_debug_map_add_function(map, &function);
                free(names);
                if (id == MEO_DEBUG_MAP_NO_ID) {
                    parser_error(parser, "invalid function record %zu", i);
                    return 0;
                }
                continue;
            }
        }
        if (meo_debug_map_add_function(map, &function) == MEO_DEBUG_MAP_NO_ID) {
            parser_error(parser, "invalid function record %zu", i);
            return 0;
        }
    }
    return 1;
}

static int parse_statements(JsonParser *parser, const JsonValue *root, MeoDebugMap *map) {
    JsonValue *items = member(root, "statements");
    if (!items || items->kind != JSON_ARRAY) {
        parser_error(parser, "debug map field 'statements' must be an array");
        return 0;
    }
    for (size_t i = 0; i < items->value.array.count; ++i) {
        JsonValue *item = items->value.array.items[i];
        if (item->kind != JSON_OBJECT || !field_id(parser, item, "id", i))
            return 0;
        MeoDebugStatement statement = {0};
        if (!number_id(parser, item, "function_id", (uint32_t)meo_debug_map_function_count(map),
                       &statement.function_id) ||
            !number_id(parser, item, "source_id", (uint32_t)meo_debug_map_source_count(map),
                       &statement.source_id) ||
            !field_bool(parser, item, "synthetic", &statement.synthetic))
            return 0;
        uint64_t number;
        if (!field_number(parser, item, "begin", &number))
            return 0;
        statement.begin = number;
        if (!field_number(parser, item, "end", &number))
            return 0;
        statement.end = number;
        JsonValue *generated = member(item, "generated");
        if (!generated) {
            parser_error(parser, "debug map statement field 'generated' is missing");
            return 0;
        }
        if (generated->kind != JSON_NULL) {
            if (generated->kind != JSON_OBJECT) {
                parser_error(parser, "debug map statement generated must be null or object");
                return 0;
            }
            uint64_t begin, end;
            if (!field_number(parser, generated, "begin_line", &begin) ||
                !field_number(parser, generated, "end_line", &end) ||
                !begin || end < begin || end > UINT32_MAX || begin > UINT32_MAX) {
                parser_error(parser, "invalid generated line range");
                return 0;
            }
            statement.has_generated = 1;
            statement.generated_begin_line = (uint32_t)begin;
            statement.generated_end_line = (uint32_t)end;
        }
        if (meo_debug_map_add_statement(map, &statement) == MEO_DEBUG_MAP_NO_ID) {
            parser_error(parser, "invalid statement record %zu", i);
            return 0;
        }
    }
    return 1;
}

static int ownership_value(const char *name, MeoDebugOwnership *result) {
    static const struct {
        const char *name;
        MeoDebugOwnership value;
    } values[] = {
        {"value", MEO_DEBUG_OWNERSHIP_VALUE}, {"strong", MEO_DEBUG_OWNERSHIP_STRONG},
        {"weak", MEO_DEBUG_OWNERSHIP_WEAK}, {"embedded", MEO_DEBUG_OWNERSHIP_EMBEDDED},
        {"borrowed", MEO_DEBUG_OWNERSHIP_BORROWED}, {"native", MEO_DEBUG_OWNERSHIP_NATIVE},
        {"unknown", MEO_DEBUG_OWNERSHIP_UNKNOWN}
    };
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
        if (!strcmp(values[i].name, name)) {
            *result = values[i].value;
            return 1;
        }
    return 0;
}

static int parse_locals(JsonParser *parser, const JsonValue *root, MeoDebugMap *map) {
    JsonValue *items = member(root, "locals");
    if (!items || items->kind != JSON_ARRAY) {
        parser_error(parser, "debug map field 'locals' must be an array");
        return 0;
    }
    for (size_t i = 0; i < items->value.array.count; ++i) {
        JsonValue *item = items->value.array.items[i];
        if (item->kind != JSON_OBJECT || !field_id(parser, item, "id", i))
            return 0;
        MeoDebugLocal local = {0};
        if (!number_id(parser, item, "function_id", (uint32_t)meo_debug_map_function_count(map),
                       &local.function_id) ||
            !number_id(parser, item, "source_id", (uint32_t)meo_debug_map_source_count(map),
                       &local.source_id) ||
            !field_string(parser, item, "name", &local.name) ||
            !field_string(parser, item, "c_name", &local.c_name) ||
            !field_string(parser, item, "type", &local.type) ||
            !field_bool(parser, item, "parameter", &local.parameter))
            return 0;
        const char *ownership;
        if (!field_string(parser, item, "ownership", &ownership) ||
            !ownership_value(ownership, &local.ownership)) {
            parser_error(parser, "debug map local has invalid ownership");
            return 0;
        }
        JsonValue *scope = member(item, "scope");
        if (!scope) {
            parser_error(parser, "debug map local field 'scope' is missing");
            return 0;
        }
        if (scope->kind != JSON_NULL) {
            if (scope->kind != JSON_OBJECT) {
                parser_error(parser, "debug map local scope must be null or object");
                return 0;
            }
            if (!field_number(parser, scope, "begin", &local.scope_begin) ||
                !field_number(parser, scope, "end", &local.scope_end)) {
                parser_error(parser, "debug map local scope has invalid bounds");
                return 0;
            }
            local.has_scope = 1;
        }
        MeoDebugField *fields = NULL;
        size_t field_count = 0;
        JsonValue *fields_value = member(item, "fields");
        if (fields_value && fields_value->kind != JSON_NULL) {
            if (fields_value->kind != JSON_ARRAY) {
                parser_error(parser, "debug map local fields must be null or array");
                return 0;
            }
            field_count = fields_value->value.array.count;
            if (field_count) {
                fields = calloc(field_count, sizeof(*fields));
                if (!fields) {
                    parser_error(parser, "out of memory for debug map fields");
                    return 0;
                }
                for (size_t j = 0; j < field_count; ++j) {
                    JsonValue *field = fields_value->value.array.items[j];
                    const char *field_name, *field_c_name, *field_type, *field_ownership;
                    if (!field || field->kind != JSON_OBJECT ||
                        !field_string(parser, field, "name", &field_name) ||
                        !field_string(parser, field, "c_name", &field_c_name) ||
                        !field_string(parser, field, "type", &field_type) ||
                        !field_string(parser, field, "ownership", &field_ownership) ||
                        !ownership_value(field_ownership, &fields[j].ownership)) {
                        free(fields);
                        parser_error(parser, "invalid debug map field record");
                        return 0;
                    }
                    fields[j].name = field_name;
                    fields[j].c_name = field_c_name;
                    fields[j].type = field_type;
                }
            }
        }
        local.fields = fields;
        local.field_count = field_count;
        if (meo_debug_map_add_local(map, &local) == MEO_DEBUG_MAP_NO_ID) {
            free(fields);
            parser_error(parser, "invalid local record %zu", i);
            return 0;
        }
        free(fields);
    }
    return 1;
}

static int handler_kind_value(const char *name, MeoDebugHandlerKind *kind) {
    if (!strcmp(name, "catch")) {
        *kind = MEO_DEBUG_HANDLER_CATCH;
        return 1;
    }
    if (!strcmp(name, "finally")) {
        *kind = MEO_DEBUG_HANDLER_FINALLY;
        return 1;
    }
    return 0;
}

static int parse_handlers(JsonParser *parser, const JsonValue *root, MeoDebugMap *map) {
    JsonValue *items = member(root, "handlers");
    if (!items)
        return 1; /* Version-1 maps written before handler metadata remain valid. */
    if (items->kind != JSON_ARRAY) {
        parser_error(parser, "debug map field 'handlers' must be an array");
        return 0;
    }
    for (size_t i = 0; i < items->value.array.count; ++i) {
        JsonValue *item = items->value.array.items[i];
        if (!item || item->kind != JSON_OBJECT ||
            !field_id(parser, item, "id", i))
            return 0;
        MeoDebugHandler handler = {0};
        const char *kind_name;
        if (!number_id(parser, item, "function_id",
                       (uint32_t)meo_debug_map_function_count(map), &handler.function_id) ||
            !number_id(parser, item, "source_id",
                       (uint32_t)meo_debug_map_source_count(map), &handler.source_id) ||
            !field_string(parser, item, "kind", &kind_name) ||
            !handler_kind_value(kind_name, &handler.kind) ||
            !field_number(parser, item, "try_begin", &handler.try_begin) ||
            !field_number(parser, item, "try_end", &handler.try_end) ||
            !field_number(parser, item, "begin", &handler.begin) ||
            !field_number(parser, item, "end", &handler.end)) {
            parser_error(parser, "invalid debug map handler record %zu", i);
            return 0;
        }
        if (meo_debug_map_add_handler(map, &handler) == MEO_DEBUG_MAP_NO_ID) {
            parser_error(parser, "invalid handler record %zu", i);
            return 0;
        }
    }
    return 1;
}

static int parse_throws(JsonParser *parser, const JsonValue *root, MeoDebugMap *map) {
    JsonValue *items = member(root, "throws");
    if (!items)
        return 1; /* Older version-1 maps omit throw-site metadata. */
    if (items->kind != JSON_ARRAY) {
        parser_error(parser, "debug map field 'throws' must be an array");
        return 0;
    }
    for (size_t i = 0; i < items->value.array.count; ++i) {
        JsonValue *item = items->value.array.items[i];
        if (!item || item->kind != JSON_OBJECT || !field_id(parser, item, "id", i))
            return 0;
        MeoDebugThrowSite site = {0};
        const char *kind_name;
        if (!number_id(parser, item, "function_id",
                       (uint32_t)meo_debug_map_function_count(map), &site.function_id) ||
            !number_id(parser, item, "source_id",
                       (uint32_t)meo_debug_map_source_count(map), &site.source_id) ||
            !field_string(parser, item, "kind", &kind_name) ||
            !field_number(parser, item, "begin", &site.begin) ||
            !field_number(parser, item, "end", &site.end)) {
            parser_error(parser, "invalid debug map throw site record %zu", i);
            return 0;
        }
        if (!strcmp(kind_name, "throw"))
            site.kind = MEO_DEBUG_THROW_SITE_THROW;
        else if (!strcmp(kind_name, "rethrow"))
            site.kind = MEO_DEBUG_THROW_SITE_RETHROW;
        else {
            parser_error(parser, "invalid debug map throw site kind");
            return 0;
        }
        JsonValue *exception_type = member(item, "exception_type");
        if (exception_type && exception_type->kind != JSON_NULL) {
            if (exception_type->kind != JSON_STRING) {
                parser_error(parser, "invalid debug map throw site exception_type");
                return 0;
            }
            site.exception_type = exception_type->value.string;
        }
        JsonValue *literal_message = member(item, "literal_message");
        if (literal_message && literal_message->kind != JSON_NULL) {
            if (literal_message->kind != JSON_STRING) {
                parser_error(parser, "invalid debug map throw site literal_message");
                return 0;
            }
            site.literal_message = literal_message->value.string;
        }
        MeoDebugField *fields = NULL;
        size_t field_count = 0;
        JsonValue *fields_value = member(item, "fields");
        if (fields_value && fields_value->kind != JSON_NULL) {
            if (fields_value->kind != JSON_ARRAY) {
                parser_error(parser, "debug map throw site fields must be null or array");
                return 0;
            }
            field_count = fields_value->value.array.count;
            if (field_count) {
                fields = calloc(field_count, sizeof(*fields));
                if (!fields) {
                    parser_error(parser, "out of memory for throw site fields");
                    return 0;
                }
                for (size_t j = 0; j < field_count; ++j) {
                    JsonValue *field = fields_value->value.array.items[j];
                    const char *field_name, *field_c_name, *field_type, *field_ownership;
                    if (!field || field->kind != JSON_OBJECT ||
                        !field_string(parser, field, "name", &field_name) ||
                        !field_string(parser, field, "c_name", &field_c_name) ||
                        !field_string(parser, field, "type", &field_type) ||
                        !field_string(parser, field, "ownership", &field_ownership) ||
                        !ownership_value(field_ownership, &fields[j].ownership)) {
                        free(fields);
                        parser_error(parser, "invalid debug map throw site field record");
                        return 0;
                    }
                    fields[j].name = field_name;
                    fields[j].c_name = field_c_name;
                    fields[j].type = field_type;
                }
            }
        }
        site.fields = fields;
        site.field_count = field_count;
        if (meo_debug_map_add_throw_site(map, &site) == MEO_DEBUG_MAP_NO_ID) {
            free(fields);
            parser_error(parser, "invalid throw site record %zu", i);
            return 0;
        }
        free(fields);
    }
    return 1;
}

MeoDebugMap *meo_debug_map_read(const char *json, size_t length,
                                char *error, size_t error_capacity) {
    if (error && error_capacity)
        error[0] = '\0';
    if (!json || !length) {
        if (error && error_capacity)
            snprintf(error, error_capacity, "empty debug map JSON");
        return NULL;
    }
    if (length > MEO_DEBUG_JSON_MAX_BYTES) {
        if (error && error_capacity)
            snprintf(error, error_capacity, "debug map JSON is larger than the accepted limit");
        return NULL;
    }
    JsonParser parser = {json, length, 0, error, error_capacity, 0};
    JsonValue *root = parse_value(&parser, 0);
    skip_space(&parser);
    if (root && parser.offset != parser.length)
        parser_error(&parser, "trailing data after JSON root at byte %zu", parser.offset);
    if (!root || parser.failed) {
        free_json(root);
        return NULL;
    }
    MeoDebugMap *map = meo_debug_map_create();
    if (!map) {
        parser_error(&parser, "out of memory while creating debug map");
        goto fail;
    }
    if (root->kind != JSON_OBJECT) {
        parser_error(&parser, "debug map root must be a JSON object");
        goto fail;
    }
    const char *format;
    uint64_t version = 0;
    if (!field_string(&parser, root, "format", &format) || strcmp(format, "meo-debug-map")) {
        parser_error(&parser, "unsupported debug map format");
        goto fail;
    }
    if (!field_number(&parser, root, "version", &version) || version != MEO_DEBUG_MAP_VERSION) {
        parser_error(&parser, "unsupported debug map version %llu", (unsigned long long)version);
        goto fail;
    }
    JsonValue *compiler = member(root, "compiler");
    JsonValue *source_root = member(root, "source_root");
    if (!compiler || compiler->kind != JSON_OBJECT ||
        !source_root || source_root->kind != JSON_OBJECT) {
        parser_error(&parser, "debug map metadata objects are missing");
        goto fail;
    }
    const char *compiler_name, *compiler_version, *root_path, *convention;
    uint64_t revision;
    if (!field_string(&parser, compiler, "name", &compiler_name) ||
        !field_string(&parser, compiler, "version", &compiler_version) ||
        !field_number(&parser, compiler, "stdlib_revision", &revision) ||
        !field_string(&parser, source_root, "path", &root_path) ||
        !field_string(&parser, source_root, "convention", &convention) ||
        !meo_debug_map_set_compiler(map, compiler_name, compiler_version, revision) ||
        !meo_debug_map_set_source_root(map, root_path, convention)) {
        if (!parser.failed)
            parser_error(&parser, "invalid debug map metadata");
        goto fail;
    }
    if (!parse_sources(&parser, root, map) || !parse_functions(&parser, root, map) ||
        !parse_statements(&parser, root, map) || !parse_locals(&parser, root, map) ||
        !parse_handlers(&parser, root, map) || !parse_throws(&parser, root, map))
        goto fail;
    free_json(root);
    return map;
fail:
    free_json(root);
    meo_debug_map_destroy(map);
    return NULL;
}
