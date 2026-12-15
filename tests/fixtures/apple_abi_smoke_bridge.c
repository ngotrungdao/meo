#include "apple_abi_smoke.h"

void vo4_abi_mixed_bridge(const struct Vo4AbiMixed *input, struct Vo4AbiMixed *output) {
    *output = vo4_abi_mixed_roundtrip(*input);
}
