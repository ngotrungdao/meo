#include <stddef.h>
#include <stdint.h>

struct MeoAbiSmoke {
    int number;
    double fraction;
    int64_t serial;
};

struct MeoAbiSmall {
    int number;
    float fraction;
};

struct MeoAbiMixed {
    int64_t serial;
    double fraction;
};

size_t meo_abi_size(void);
size_t meo_abi_alignment(void);
size_t meo_abi_fraction_offset(void);
size_t meo_abi_serial_offset(void);
struct MeoAbiSmoke meo_abi_roundtrip(struct MeoAbiSmoke value);
struct MeoAbiSmall meo_abi_small_roundtrip(struct MeoAbiSmall value);
struct MeoAbiMixed meo_abi_mixed_roundtrip(struct MeoAbiMixed value);
int meo_abi_mixed_accept(struct MeoAbiMixed value, int64_t serial, double fraction);
struct MeoAbiMixed meo_abi_mixed_make(int64_t serial, double fraction);
void meo_abi_mixed_bridge(const struct MeoAbiMixed *input, struct MeoAbiMixed *output);
void meo_abi_perturb(double value);
void meo_abi_update(struct MeoAbiSmoke *value, const struct MeoAbiSmoke *same);
