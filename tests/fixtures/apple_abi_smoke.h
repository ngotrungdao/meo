#include <stddef.h>
#include <stdint.h>

struct Vo4AbiSmoke {
    int number;
    double fraction;
    int64_t serial;
};

struct Vo4AbiSmall {
    int number;
    float fraction;
};

struct Vo4AbiMixed {
    int64_t serial;
    double fraction;
};

size_t vo4_abi_size(void);
size_t vo4_abi_alignment(void);
size_t vo4_abi_fraction_offset(void);
size_t vo4_abi_serial_offset(void);
struct Vo4AbiSmoke vo4_abi_roundtrip(struct Vo4AbiSmoke value);
struct Vo4AbiSmall vo4_abi_small_roundtrip(struct Vo4AbiSmall value);
struct Vo4AbiMixed vo4_abi_mixed_roundtrip(struct Vo4AbiMixed value);
int vo4_abi_mixed_accept(struct Vo4AbiMixed value, int64_t serial, double fraction);
struct Vo4AbiMixed vo4_abi_mixed_make(int64_t serial, double fraction);
void vo4_abi_mixed_bridge(const struct Vo4AbiMixed *input, struct Vo4AbiMixed *output);
void vo4_abi_perturb(double value);
void vo4_abi_update(struct Vo4AbiSmoke *value, const struct Vo4AbiSmoke *same);
