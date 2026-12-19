typedef vo4_n3_opt_vo4_t6f7074_m6f7074_s526f77 MaybeRow;
typedef vo4_n3_opt_string MaybeString;
typedef vo4_t6f7074_m6f7074_s4261746368_f655f726f7773_0_pair Pair;
typedef vo4_p3_opt_struct_Batch Batch;
typedef vo4_t6f7074_m6f7074_s4261746368_owned Snapshot;
typedef vo4_p3_opt_array_list_nullable_vo4_t6f7074_m6f7074_s526f77 Rows;
typedef vo4_p3_opt_array_list_nullable_string Names;
#define release_batch vo4_p3_opt_struct_release_vo4_t6f7074_m6f7074_s4261746368
#define release_rows vo4_p3_opt_array_release_list_nullable_vo4_t6f7074_m6f7074_s526f77
#define release_names vo4_p3_opt_array_release_list_nullable_string

static unsigned char text[] = {'a', 0, 'b'};
static vo4_n3_opt_int32 marks[] = {{1, 0}, {0, 99}, {1, -5}};
static MaybeRow rows[] = {
    {0, {{NULL, 99}, {NULL, 99, 1}}},
    {1, {{text, 3}, {marks, 3, 1}}}
};
static MaybeString names[] = {{0, {NULL, 99}}, {1, {NULL, 0}}, {1, {text, 3}}, {0, {NULL, 0}}};
