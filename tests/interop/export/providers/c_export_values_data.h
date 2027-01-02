typedef meo_p6_values_struct_Key Key;
typedef meo_p6_values_struct_Metrics Metrics;
typedef meo_p6_values_struct_Student Student;
typedef meo_p6_values_struct_School School;
typedef meo_t76616c756573_m76616c756573_s5363686f6f6c_f6469726563746f72794368696c64_0_pair Pair;
typedef meo_t76616c756573_m76616c756573_s5363686f6f6c_owned Snapshot;
typedef meo_p6_values_array_list_meo_t76616c756573_m76616c756573_s53747564656e74 Students;
#define release_snapshot meo_p6_values_struct_release_meo_t76616c756573_m76616c756573_s5363686f6f6c
#define release_students meo_p6_values_array_release_list_meo_t76616c756573_m76616c756573_s53747564656e74
#define RIGHTS (UINT64_C(1) << 63 | UINT64_C(1))

static int32_t scores[] = {3, 3};
static unsigned char name[] = "Ada";
static Key keys[] = {{{name, 3}}, {{name, 3}}};
static Student student = {
    {name, 3}, {{1, 0}, {0, 0.0}, {1, 0}, {0, 0}, -3, RIGHTS},
    {1, 0}, {scores, 1, 1}
};
