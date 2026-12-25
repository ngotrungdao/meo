#include "apple_abi_smoke.h"
#include <stdio.h>

void meo_abi_perturb(double value) {
    volatile double used = value;
    (void)used;
}

int main(void) {
    struct MeoAbiSmoke input = {40, 1.0, 100};
    if (meo_abi_size() != sizeof(input) ||
        meo_abi_alignment() != offsetof(struct { char prefix; struct MeoAbiSmoke value; }, value) ||
        meo_abi_fraction_offset() != offsetof(struct MeoAbiSmoke, fraction) ||
        meo_abi_serial_offset() != offsetof(struct MeoAbiSmoke, serial))
        return 1;
    struct MeoAbiSmoke output = meo_abi_roundtrip(input);
    if (output.number != 42 || output.fraction != 1.5 || output.serial != 103)
        return 2;
    meo_abi_update(&output, &output);
    if (output.number != 43 || output.serial != 43)
        return 3;
    struct MeoAbiSmoke separate = {9, 0.0, 0};
    meo_abi_update(&output, &separate);
    if (output.number != 44 || output.serial != 9 || separate.number != 9)
        return 4;
    struct MeoAbiSmall small = meo_abi_small_roundtrip((struct MeoAbiSmall){40, 1.0f});
    if (small.number != 42 || small.fraction != 1.5f)
        return 5;
    int bad_argument = 0, bad_result = 0, bad_roundtrip = 0;
    for (int i = 0; i < 4; ++i) {
        int64_t serial = 100 + i;
        double fraction = 1.0 + i;
        struct MeoAbiMixed input_mixed = {serial, fraction};
        if (!meo_abi_mixed_accept(input_mixed, serial, fraction))
            bad_argument = 1;
        struct MeoAbiMixed made = meo_abi_mixed_make(serial, fraction);
        if (made.serial != serial || made.fraction != fraction)
            bad_result = 1;
        struct MeoAbiMixed mixed = meo_abi_mixed_roundtrip(input_mixed);
        if (mixed.serial != serial + 3 || mixed.fraction != fraction + 0.5)
            bad_roundtrip = 1;
    }
    if (bad_argument) fputs("mixed struct argument mismatch\n", stderr);
    if (bad_result) fputs("mixed struct result mismatch\n", stderr);
    if (bad_roundtrip) fputs("mixed struct round-trip mismatch\n", stderr);
    if (bad_argument || bad_result || bad_roundtrip) return 6;
    return 0;
}
