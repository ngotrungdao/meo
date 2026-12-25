#include "led_device.h"

/* Hardware diagnostic only: a heartbeat is not a Meo self-check result. */
int main(void) {
    if (led_init() != 0) for (;;) sleep_ms(1000);
    for (;;) {
        led_put(1);
        sleep_ms(1000);
        led_put(0);
        sleep_ms(1000);
    }
}
