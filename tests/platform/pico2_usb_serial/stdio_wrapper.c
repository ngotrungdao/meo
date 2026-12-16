#include <stdio.h>

#include "pico/stdlib.h"

extern int vo4_generated_main(void);

int main(void) {
    if (!stdio_init_all()) {
        return 2;
    }

    puts("VO4_USB_TEST_BEGIN: weak_cleanup regression fixture");
    puts("Expected Vo4 output:");
    fflush(stdout);

    int result = vo4_generated_main();
    if (result != 0) {
        printf("VO4_USB_ENTRY_RETURNED_NONZERO: %d\n", result);
        fflush(stdout);
        return 1;
    }

    puts("VO4_USB_ENTRY_RETURNED_ZERO");
    fflush(stdout);
    return 0;
}
