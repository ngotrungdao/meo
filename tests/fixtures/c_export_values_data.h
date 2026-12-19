typedef vo4_p6_values_struct_Key Key;
typedef vo4_p6_values_struct_Metrics Metrics;
typedef vo4_p6_values_struct_Student Student;
typedef vo4_p6_values_struct_School School;
typedef vo4_t76616c756573_m76616c756573_s5363686f6f6c_f655f6469726563746f7279_0_pair Pair;
typedef vo4_t76616c756573_m76616c756573_s5363686f6f6c_owned Snapshot;
typedef vo4_p6_values_array_list_vo4_t76616c756573_m76616c756573_s53747564656e74 Students;
#define release_snapshot vo4_p6_values_struct_release_vo4_t76616c756573_m76616c756573_s5363686f6f6c
#define release_students vo4_p6_values_array_release_list_vo4_t76616c756573_m76616c756573_s53747564656e74
#define RIGHTS (UINT64_C(1) << 63 | UINT64_C(1))

static int32_t scores[] = {3, 3};
static unsigned char name[] = "Ada";
static Key keys[] = {{{name, 3}}, {{name, 3}}};
static Student student = {
    {name, 3}, {{1, 0}, {0, 8.5}, {1, 0}, {0, 0xd800}, -3, RIGHTS},
    {1, 0}, {scores, 1, 1}
};
