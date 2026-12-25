#include <stdio.h>

#include "pico/stdlib.h"

extern int meo_generated_main(void);

int main(void) {
    if (!stdio_init_all()) {
        return 2;
    }

    puts("MEO_USB_TEST_BEGIN: weak_cleanup regression fixture");
    puts("Expected Meo output:");
    fflush(stdout);

    int result = meo_generated_main();
    if (result != 0) {
        printf("MEO_USB_ENTRY_RETURNED_NONZERO: %d\n", result);
        fflush(stdout);
        return 1;
    }

    puts("MEO_USB_ENTRY_RETURNED_ZERO");
    fflush(stdout);
    return 0;
}
