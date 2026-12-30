typedef meo_n3_opt_meo_t6f7074_m6f7074_s526f77 MaybeRow;
typedef meo_n3_opt_string MaybeString;
typedef meo_t6f7074_m6f7074_s4261746368_f655f726f7773_0_pair Pair;
typedef meo_p3_opt_struct_Batch Batch;
typedef meo_t6f7074_m6f7074_s4261746368_owned Snapshot;
typedef meo_p3_opt_array_list_nullable_meo_t6f7074_m6f7074_s526f77 Rows;
typedef meo_p3_opt_array_list_nullable_string Names;
#define release_batch meo_p3_opt_struct_release_meo_t6f7074_m6f7074_s4261746368
#define release_rows meo_p3_opt_array_release_list_nullable_meo_t6f7074_m6f7074_s526f77
#define release_names meo_p3_opt_array_release_list_nullable_string

static unsigned char text[] = {'a', 0, 'b'};
static meo_n3_opt_int32 marks[] = {{1, 0}, {0, 99}, {1, -5}};
static MaybeRow rows[] = {
    {0, {{NULL, 99}, {NULL, 99, 1}}},
    {1, {{text, 3}, {marks, 3, 1}}}
};
static MaybeString names[] = {{0, {NULL, 99}}, {1, {NULL, 0}}, {1, {text, 3}}, {0, {NULL, 0}}};
