#include "apple_abi_smoke.h"

size_t meo_abi_size(void) { return sizeof(struct MeoAbiSmoke); }
size_t meo_abi_alignment(void) {
    return offsetof(struct { char prefix; struct MeoAbiSmoke value; }, value);
}
size_t meo_abi_fraction_offset(void) { return offsetof(struct MeoAbiSmoke, fraction); }
size_t meo_abi_serial_offset(void) { return offsetof(struct MeoAbiSmoke, serial); }

struct MeoAbiSmoke meo_abi_roundtrip(struct MeoAbiSmoke value) {
    value.number += 2;
    value.fraction += 0.5;
    value.serial += 3;
    return value;
}

struct MeoAbiSmall meo_abi_small_roundtrip(struct MeoAbiSmall value) {
    value.number += 2;
    value.fraction += 0.5f;
    return value;
}

struct MeoAbiMixed meo_abi_mixed_roundtrip(struct MeoAbiMixed value) {
    value.serial += 3;
    value.fraction += 0.5;
    return value;
}

int meo_abi_mixed_accept(struct MeoAbiMixed value, int64_t serial, double fraction) {
    return value.serial == serial && value.fraction == fraction;
}

struct MeoAbiMixed meo_abi_mixed_make(int64_t serial, double fraction) {
    struct MeoAbiMixed value = {serial, fraction};
    meo_abi_perturb(123.0);
    return value;
}

void meo_abi_update(struct MeoAbiSmoke *value, const struct MeoAbiSmoke *same) {
    value->number += 1;
    value->serial = same->number;
}
