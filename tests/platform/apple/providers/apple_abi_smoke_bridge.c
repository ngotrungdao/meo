#include "apple_abi_smoke.h"

void meo_abi_mixed_bridge(const struct MeoAbiMixed *input, struct MeoAbiMixed *output) {
    *output = meo_abi_mixed_roundtrip(*input);
}
