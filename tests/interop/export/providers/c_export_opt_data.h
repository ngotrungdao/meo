typedef meo_p3_opt_struct_MaybeRow MaybeRow;
typedef meo_p3_opt_struct_MaybeString MaybeString;
typedef meo_t6f7074_m6f7074_s4261746368_f726f7773_0_pair Pair;
typedef meo_p3_opt_struct_Batch Batch;
typedef meo_t6f7074_m6f7074_s4261746368_owned Snapshot;
typedef meo_p3_opt_array_list_meo_t6f7074_m6f7074_s4d61796265526f77 Rows;
typedef meo_p3_opt_array_list_meo_t6f7074_m6f7074_s4d61796265537472696e67 Names;
#define release_batch meo_p3_opt_struct_release_meo_t6f7074_m6f7074_s4261746368
#define release_rows meo_p3_opt_array_release_list_meo_t6f7074_m6f7074_s4d61796265526f77
#define release_names meo_p3_opt_array_release_list_meo_t6f7074_m6f7074_s4d61796265537472696e67

static unsigned char text[] = {'a', 0, 'b'};
static meo_p3_opt_struct_MaybeInt32 marks[] = {{1, 0}, {0, 0}, {1, -5}};
static MaybeRow rows[] = {
    {0, {{NULL, 0}, {NULL, 0, 0}}},
    {1, {{text, 3}, {marks, 3, 1}}}
};
static MaybeString names[] = {{0, {NULL, 0}}, {1, {NULL, 0}}, {1, {text, 3}}, {0, {NULL, 0}}};
