#include "apple_abi_smoke.h"

int main(void) {
    struct MeoAbiMixed input = {100, 1.0}, output = {0, 0.0};
    meo_abi_mixed_bridge(&input, &output);
    if (input.serial != 100 || input.fraction != 1.0 ||
        output.serial != 103 || output.fraction != 1.5)
        return 1;
    meo_abi_mixed_bridge(&input, &input);
    return input.serial != 103 || input.fraction != 1.5;
}
