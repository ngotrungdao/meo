#include "apple_abi_smoke.h"

size_t vo4_abi_size(void) { return sizeof(struct Vo4AbiSmoke); }
size_t vo4_abi_alignment(void) {
    return offsetof(struct { char prefix; struct Vo4AbiSmoke value; }, value);
}
size_t vo4_abi_fraction_offset(void) { return offsetof(struct Vo4AbiSmoke, fraction); }
size_t vo4_abi_serial_offset(void) { return offsetof(struct Vo4AbiSmoke, serial); }

struct Vo4AbiSmoke vo4_abi_roundtrip(struct Vo4AbiSmoke value) {
    value.number += 2;
    value.fraction += 0.5;
    value.serial += 3;
    return value;
}

struct Vo4AbiSmall vo4_abi_small_roundtrip(struct Vo4AbiSmall value) {
    value.number += 2;
    value.fraction += 0.5f;
    return value;
}

struct Vo4AbiMixed vo4_abi_mixed_roundtrip(struct Vo4AbiMixed value) {
    value.serial += 3;
    value.fraction += 0.5;
    return value;
}

int vo4_abi_mixed_accept(struct Vo4AbiMixed value, int64_t serial, double fraction) {
    return value.serial == serial && value.fraction == fraction;
}

struct Vo4AbiMixed vo4_abi_mixed_make(int64_t serial, double fraction) {
    struct Vo4AbiMixed value = {serial, fraction};
    vo4_abi_perturb(123.0);
    return value;
}

void vo4_abi_update(struct Vo4AbiSmoke *value, const struct Vo4AbiSmoke *same) {
    value->number += 1;
    value->serial = same->number;
}
