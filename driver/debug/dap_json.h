#ifndef VO4_DAP_JSON_H
#define VO4_DAP_JSON_H

#include <stddef.h>

typedef enum {
    VO4_JSON_NULL,
    VO4_JSON_BOOL,
    VO4_JSON_NUMBER,
    VO4_JSON_STRING,
    VO4_JSON_ARRAY,
    VO4_JSON_OBJECT
} Vo4JsonKind;

typedef struct Vo4Json Vo4Json;
struct Vo4Json {
    Vo4JsonKind kind;
    union {
        int boolean;
        char *text;
        struct {
            Vo4Json **items;
            size_t count;
        } array;
        struct {
            char **keys;
            Vo4Json **values;
            size_t count;
        } object;
    } u;
};

Vo4Json *vo4_json_parse(const char *text, size_t length, char *error, size_t error_capacity);
void vo4_json_free(Vo4Json *value);
int vo4_json_serialize(const Vo4Json *value, char **text, size_t *length);
Vo4Json *vo4_json_member(const Vo4Json *object, const char *key);
int vo4_json_set(Vo4Json *object, const char *key, Vo4Json *value);
int vo4_json_remove(Vo4Json *object, const char *key);
void vo4_json_array_remove(Vo4Json *array, size_t index);
Vo4Json *vo4_json_new_string(const char *text);
Vo4Json *vo4_json_new_number_unsigned(unsigned long long value);

#endif
