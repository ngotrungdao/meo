#ifndef MEO_EMIT_C_TYPES_H
#define MEO_EMIT_C_TYPES_H

#include "core/compiler_internal.h"

const char *emit_c_type(Type type);
const char *emit_c_reply_abi(Type type);
const char *emit_c_reply_array(const Binding *slot);
void emit_c_reply_parameters(FILE *out, const Binding *reply, int named);
const char *emit_c_reply_suffix(const Binding *reply);
const char *emit_c_native_record(StructType *structure);
int64_t emit_c_integer_min(Type type);
int64_t emit_c_integer_max(Type type);
int emit_c_native_field_unsigned(Type type);
const char *emit_c_native_field_read(Type type, const char *code);
const char *emit_c_native_field_write(Type type, const char *code, int signed_value);
const char *emit_c_native_transfer_literal(const Binding *parameter);
const char *emit_c_enum_backing_type(int backing);
int emit_c_enum_backing_unsigned(int backing);
const char *emit_c_character_literal(const char *text);
const char *emit_c_enum_integer_literal(StructType *enumeration, uint64_t value);
const char *emit_c_enum_member(StructType *enumeration, EnumMember *member);
const char *emit_c_struct_default(StructType *structure);
const char *emit_c_value_default(Type type);
const char *emit_c_enum_valid_expression(StructType *enumeration, const char *value);
void emit_c_enum_type(FILE *output, StructType *enumeration);

#endif
