#ifndef MEO_C_LIBRARY_PLAN_H
#define MEO_C_LIBRARY_PLAN_H
#include "core/compiler_internal.h"
/* Private selected-C-target facts. These helpers perform no output or host IO. */
int library_export(Function *function);
int library_buffer_parameter(Binding *parameter);
int library_array_parameter(Binding *parameter);
int library_array_copyback(Binding *parameter);
int library_array_output(Binding *parameter);
Type library_array_element(Binding *parameter);
int library_nested_array(Binding *parameter);
int library_general_list(int tag);
int library_collection_adapter(Binding *parameter);
int library_collection_input(Binding *parameter);
int library_collection_copyback(Binding *parameter);
int library_has_copyback_plan(Function *function);
int library_collection_output(Binding *parameter);
int library_input_child(int tag);
int library_collection_contains(int tag, int (*matches)(Type));
int library_has_nested_array(void);
int library_abi_version(void);
int library_has_string_array(void);
const char *library_scalar_type(Type type, int header);
const char *library_nested_row_type_name(int header);
const char *library_nested_array_helper_name(void);
const char *library_array_type_name(Type type, int header);
const char *library_plan_collection_leaf_name(Type type);
const char *library_plan_collection_shape(int tag);
const char *library_array_type_name_for(Binding *parameter, int header);
const char *library_array_release_name(Type type, int header);
const char *library_array_release_name_for(Binding *parameter, int header);
int library_array_registry_type(Binding *parameter);
int library_same_array_output(Binding *left, Binding *right);
int library_first_array_output(Function *target, Binding *wanted);
const char *library_struct_type(StructType *structure);
const char *library_image_struct_type(StructType *structure);
const char *library_struct_helper(StructType *structure, const char *suffix);
int library_type_contains_struct(Type type, StructType *wanted);
int library_input_contains_struct(int tag, StructType *wanted);
int library_struct_is_public(StructType *wanted);
const char *library_legacy_struct_type(StructType *structure);
const char *library_array_element_c_type(Type type, int header);
const char *library_struct_field_type(Binding *field, int header);
const char *library_prefix(void);
const char *library_ranges_overlap_name(void);
const char *library_plan_input_name(Function *function, unsigned index, unsigned depth);
const char *library_plan_input_item_type(int tag, const char *name, int header);
const char *library_plan_output_prefix_for(Binding *parameter);
const char *library_plan_managed_field_prefix(StructType *s, Binding *field);
const char *library_plan_managed_result_type(StructType *s);
const char *library_plan_managed_release_name(StructType *s);
int library_plan_managed_result_exported(StructType *s);
void plan_c_library_namespace(int standalone);
#endif
