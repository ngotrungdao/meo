#ifndef VO4_EMIT_C_VALUES_H
#define VO4_EMIT_C_VALUES_H

#include "core/compiler_internal.h"

int emit_c_managed_struct(Type type);
int emit_c_is_null(Expression *expression);
int emit_c_has_callable_weak_references(StructType *structure);
const char *emit_c_struct_weak_visitor(Type type);
int emit_c_managed_value(Type type);
const char *emit_c_struct_helper(Type type, const char *prefix);
const char *emit_c_text_slot(const char *slot, Type type);
/* Return the generated owner name, or NULL for unmanaged storage. */
const char *emit_c_track_text(FILE *output, int *temporary_id, const char *slot);
const char *emit_c_track_storage(FILE *output, int *temporary_id, const char *slot, Type type);
void emit_c_clear_moved_storage(FILE *output, const char *slot, Type type);
void emit_c_drop_storage(FILE *output, const char *slot, Type type);
Value emit_c_unpack_storage(Value storage, const char *guard);
const char *emit_c_value_equality(Value left, Value right);
const char *emit_c_map_hash_code(Type type, const char *value, const char *seed);

#endif
