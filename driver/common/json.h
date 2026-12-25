#ifndef MEO_JSON_H
#define MEO_JSON_H

#include <stddef.h>

typedef enum {
    MEO_JSON_NULL,
    MEO_JSON_BOOL,
    MEO_JSON_NUMBER,
    MEO_JSON_STRING,
    MEO_JSON_ARRAY,
    MEO_JSON_OBJECT
} MeoJsonKind;

typedef struct MeoJson MeoJson;
struct MeoJson {
    MeoJsonKind kind;
    union {
        int boolean;
        char *text;
        struct {
            MeoJson **items;
            size_t count;
        } array;
        struct {
            char **keys;
            MeoJson **values;
            size_t count;
        } object;
    } u;
};

MeoJson *meo_json_parse(const char *text, size_t length, char *error, size_t error_capacity);
void meo_json_free(MeoJson *value);
int meo_json_serialize(const MeoJson *value, char **text, size_t *length);
MeoJson *meo_json_member(const MeoJson *object, const char *key);
int meo_json_set(MeoJson *object, const char *key, MeoJson *value);
int meo_json_remove(MeoJson *object, const char *key);
void meo_json_array_remove(MeoJson *array, size_t index);
MeoJson *meo_json_new_string(const char *text);
MeoJson *meo_json_new_number_unsigned(unsigned long long value);
MeoJson *meo_json_new_number_signed(long long value);
MeoJson *meo_json_new_bool(int value);
MeoJson *meo_json_new_null(void);
MeoJson *meo_json_new_object(void);
MeoJson *meo_json_new_array(void);
int meo_json_append(MeoJson *array, MeoJson *value);
MeoJson *meo_json_clone(const MeoJson *value);

#endif
